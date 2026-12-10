#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <spa/utils/result.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <string>

#include "platform/audio_backends.hpp"
#include "platform/host_time.hpp"

namespace harker::platform {
namespace {

// The stream's time report is rewritten once per graph cycle. Anything older
// than this means the graph is not running the stream.
constexpr std::int64_t kMaxReportAgeNs = 1'000'000'000;

// Playback through the PipeWire daemon, the default audio server on Linux.
//
// Known limit: PipeWire 1.0 hands a stream 16 KiB buffers, so the render
// callback runs only every 341 ms at 48 kHz. The song clock below is not
// affected, but a hit sound triggered from the game thread is mixed at the
// next callback, up to that much later. A pw_filter would be called once per
// graph cycle instead; see README.
class PipeWireOutput final : public AudioOutput {
 public:
  explicit PipeWireOutput(const AudioConfig& config) : config_(config) {
    events_.version = PW_VERSION_STREAM_EVENTS;
    events_.process = &PipeWireOutput::on_process;
  }

  ~PipeWireOutput() override { stop(); }

  bool start() override {
    pw_init(nullptr, nullptr);

    loop_ = pw_thread_loop_new("harker-audio", nullptr);
    if (loop_ == nullptr) {
      error_ = "pw_thread_loop_new failed";
      return false;
    }

    // Ask for 10 ms buffers; the daemon may give a different size.
    const std::string latency = std::to_string(config_.sample_rate / 100) + "/" +
                                std::to_string(config_.sample_rate);
    struct pw_properties* props = pw_properties_new(
        PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Playback", PW_KEY_MEDIA_ROLE, "Game",
        PW_KEY_APP_NAME, "harker", PW_KEY_NODE_LATENCY, latency.c_str(), nullptr);
    if (props == nullptr) {
      error_ = "pw_properties_new failed";
      return false;
    }
    if (!config_.target.empty()) {
      pw_properties_set(props, PW_KEY_TARGET_OBJECT, config_.target.c_str());
    }

    // pw_stream_new_simple() keeps the pointer to the events struct and reads
    // it on every callback, so it must live as long as the stream. (The format
    // pod passed to pw_stream_connect() is copied and may go away.)
    stream_ = pw_stream_new_simple(pw_thread_loop_get_loop(loop_), "harker-audio", props, &events_,
                                   this);
    if (stream_ == nullptr) {
      error_ = "pw_stream_new_simple failed";
      return false;
    }

    std::uint8_t param[1024];
    struct spa_pod_builder builder = SPA_POD_BUILDER_INIT(param, sizeof(param));
    struct spa_audio_info_raw info = {};
    info.format = SPA_AUDIO_FORMAT_F32;
    info.rate = config_.sample_rate;
    info.channels = config_.channels;
    const struct spa_pod* params[1] = {spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat,
                                                                  &info)};

    const enum pw_stream_flags flags = static_cast<enum pw_stream_flags>(
        PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS);
    pw_thread_loop_lock(loop_);
    const int rc = pw_stream_connect(stream_, PW_DIRECTION_OUTPUT, PW_ID_ANY, flags, params, 1);
    pw_thread_loop_unlock(loop_);
    if (rc < 0) {
      error_ = std::string("pw_stream_connect: ") + spa_strerror(rc);
      return false;
    }

    if (pw_thread_loop_start(loop_) < 0) {
      error_ = "pw_thread_loop_start failed";
      return false;
    }
    return true;
  }

  void stop() override {
    // The next stream reports its clock from zero again; remember how far the
    // song had got so the clock stays continuous across stop()/start().
    // Otherwise the song clock freezes at the pause point while the music
    // carries on.
    const ClockSample last = clock();
    if (last.rate > 0) resume_offset_.store(last.frames, std::memory_order_relaxed);
    have_origin_.store(false, std::memory_order_relaxed);

    if (loop_ != nullptr) pw_thread_loop_stop(loop_);
    if (stream_ != nullptr) pw_stream_destroy(stream_);
    if (loop_ != nullptr) pw_thread_loop_destroy(loop_);
    stream_ = nullptr;
    loop_ = nullptr;
  }

  // Reads the stream's own clock. PipeWire refreshes its time report once per
  // graph cycle and keeps it readable from any thread, so the game thread asks
  // for it directly instead of waiting for the next audio callback.
  ClockSample clock() const override {
    ClockSample sample;
    if (stream_ == nullptr) return sample;

    struct pw_time time;
    if (pw_stream_get_time_n(stream_, &time, sizeof(time)) != 0) return sample;
    if (time.now <= 0 || time.rate.num == 0 || time.rate.denom == 0) return sample;

    // pw_stream_get_nsec() reads CLOCK_MONOTONIC, the clock `time.now` is on.
    const std::int64_t now = static_cast<std::int64_t>(pw_stream_get_nsec(stream_));
    const std::int64_t elapsed_ns = now - time.now;
    // Until the graph has picked the stream up, its time report can be very
    // old. A report that old says nothing about now, so it is not used; the
    // same goes for a graph that has stopped running.
    if (elapsed_ns < 0 || elapsed_ns > kMaxReportAgeNs) return sample;

    // ticks counts in the graph's own unit from wherever the graph clock stood
    // when this stream started, so that origin is remembered once.
    if (!have_origin_.load(std::memory_order_relaxed)) {
      ticks_origin_.store(static_cast<std::int64_t>(time.ticks), std::memory_order_relaxed);
      have_origin_.store(true, std::memory_order_relaxed);
    }

    // ticks is how far the graph has got with this stream and delay is how long
    // the graph and the device take to play what it has taken. Both are in the
    // graph's unit, which `rate` converts to seconds. The listener hears that
    // difference, moved forward by the time since the report was written.
    const long double seconds =
        (static_cast<long double>(static_cast<std::int64_t>(time.ticks)) -
         static_cast<long double>(ticks_origin_.load(std::memory_order_relaxed)) -
         static_cast<long double>(time.delay)) *
            static_cast<long double>(time.rate.num) / static_cast<long double>(time.rate.denom) +
        static_cast<long double>(elapsed_ns) / 1e9L;

    sample.frames = resume_offset_.load(std::memory_order_relaxed) +
                    static_cast<std::int64_t>(std::llround(seconds * config_.sample_rate));
    sample.host_ns = host_from_native_clock(now);
    sample.rate = config_.sample_rate;
    return sample;
  }

  const char* name() const override { return "pipewire"; }
  const std::string& last_error() const override { return error_; }

 private:
  static void on_process(void* data) { static_cast<PipeWireOutput*>(data)->process(); }

  // Runs on PipeWire's realtime data thread.
  void process() {
    struct pw_buffer* buffer = pw_stream_dequeue_buffer(stream_);
    if (buffer == nullptr) return;
    struct spa_buffer* spa = buffer->buffer;
    float* out = static_cast<float*>(spa->datas[0].data);
    if (out == nullptr) {
      pw_stream_queue_buffer(stream_, buffer);
      return;
    }

    const std::size_t stride = sizeof(float) * static_cast<std::size_t>(config_.channels);
    const std::size_t frames = spa->datas[0].maxsize / stride;
    config_.render(config_.ctx, out, frames);

    spa->datas[0].chunk->offset = 0;
    spa->datas[0].chunk->stride = static_cast<std::int32_t>(stride);
    spa->datas[0].chunk->size = frames * stride;
    pw_stream_queue_buffer(stream_, buffer);
  }

  AudioConfig config_;
  struct pw_thread_loop* loop_ = nullptr;
  struct pw_stream* stream_ = nullptr;
  struct pw_stream_events events_{};
  mutable std::atomic<bool> have_origin_{false};
  mutable std::atomic<std::int64_t> ticks_origin_{0};
  // The frames the previous stream had played, added to the next one's clock
  // so that pausing and resuming does not restart the clock.
  std::atomic<std::int64_t> resume_offset_{0};
  std::string error_;
};

}  // namespace

std::unique_ptr<AudioOutput> make_pipewire_output(const AudioConfig& config) {
  return std::make_unique<PipeWireOutput>(config);
}

}  // namespace harker::platform
