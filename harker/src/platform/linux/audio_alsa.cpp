#include <alsa/asoundlib.h>

#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "platform/audio_backends.hpp"
#include "platform/host_time.hpp"

namespace harker::platform {
namespace {

constexpr unsigned kLatencyUs = 30000;        // size of the device ring buffer
constexpr snd_pcm_uframes_t kPeriodFrames = 480;  // rendered and written at a time

// Playback straight to an ALSA device. This is the fallback for systems
// without PipeWire; it is also what PipeWire's own ALSA plugin ends up driving.
class AlsaOutput final : public AudioOutput {
 public:
  explicit AlsaOutput(const AudioConfig& config) : config_(config) {}

  ~AlsaOutput() override { stop(); }

  bool start() override {
    const char* device = config_.target.empty() ? "default" : config_.target.c_str();
    int rc = snd_pcm_open(&pcm_, device, SND_PCM_STREAM_PLAYBACK, 0);
    if (rc < 0) {
      error_ = std::string("snd_pcm_open(") + device + "): " + snd_strerror(rc);
      return false;
    }

    rc = snd_pcm_set_params(pcm_, SND_PCM_FORMAT_FLOAT_LE, SND_PCM_ACCESS_RW_INTERLEAVED,
                            static_cast<unsigned>(config_.channels),
                            static_cast<unsigned>(config_.sample_rate), 1, kLatencyUs);
    if (rc < 0) {
      error_ = std::string("snd_pcm_set_params: ") + snd_strerror(rc);
      close_device();
      return false;
    }

    // Ask for CLOCK_MONOTONIC timestamps so they can be compared with the host
    // clock. Best effort: if the device refuses, the timestamps arrive on
    // another clock and host_from_native_clock() falls back to "now".
    snd_pcm_sw_params_t* sw = nullptr;
    snd_pcm_sw_params_alloca(&sw);
    if (snd_pcm_sw_params_current(pcm_, sw) == 0) {
      snd_pcm_sw_params_set_tstamp_type(pcm_, sw, SND_PCM_TSTAMP_TYPE_MONOTONIC);
      snd_pcm_sw_params(pcm_, sw);
    }

    rc = snd_pcm_prepare(pcm_);
    if (rc < 0) {
      error_ = std::string("snd_pcm_prepare: ") + snd_strerror(rc);
      close_device();
      return false;
    }

    running_.store(true);
    thread_ = std::thread([this] { run(); });
    return true;
  }

  void stop() override {
    if (running_.exchange(false) && thread_.joinable()) thread_.join();
    close_device();
  }

  ClockSample clock() const override { return mailbox_.read(); }
  const char* name() const override { return "alsa"; }
  const std::string& last_error() const override { return error_; }

 private:
  void close_device() {
    if (pcm_ == nullptr) return;
    snd_pcm_drop(pcm_);
    snd_pcm_close(pcm_);
    pcm_ = nullptr;
  }

  // The audio thread. snd_pcm_writei blocks until the device has room.
  void run() {
    const std::size_t channels = static_cast<std::size_t>(config_.channels);
    std::vector<float> buffer(kPeriodFrames * channels);

    while (running_.load(std::memory_order_relaxed)) {
      config_.render(config_.ctx, buffer.data(), kPeriodFrames);
      const snd_pcm_sframes_t n = snd_pcm_writei(pcm_, buffer.data(), kPeriodFrames);
      if (n < 0) {
        // An underrun means the device played everything it was given and then
        // ran dry, so `written_` is still what has been heard. Recover and go on.
        if (snd_pcm_recover(pcm_, static_cast<int>(n), 1) < 0) break;
        continue;
      }
      written_ += n;
      publish_clock(written_);
    }
  }

  void publish_clock(std::int64_t written) {
    snd_pcm_status_t* status = nullptr;
    snd_pcm_status_alloca(&status);
    if (snd_pcm_status(pcm_, status) < 0) return;

    // One snapshot of the device: how much is still waiting in the ring, and
    // the time that reading belongs to.
    const snd_pcm_sframes_t delay = snd_pcm_status_get_delay(status);
    snd_htimestamp_t stamp;
    snd_pcm_status_get_htstamp(status, &stamp);

    ClockSample sample;
    sample.frames = written - delay;
    sample.host_ns = host_from_native_clock(static_cast<std::int64_t>(stamp.tv_sec) *
                                                1'000'000'000 +
                                            stamp.tv_nsec);
    sample.rate = config_.sample_rate;
    mailbox_.publish(sample);
  }

  AudioConfig config_;
  snd_pcm_t* pcm_ = nullptr;
  ClockMailbox mailbox_;
  std::atomic<bool> running_{false};
  std::thread thread_;
  std::string error_;
  // How many frames have been written, kept across stop()/start(): the clock
  // goes on from where it paused instead of restarting at zero, which would
  // leave the song clock frozen at the pause point while the music plays on.
  std::int64_t written_ = 0;
};

}  // namespace

std::unique_ptr<AudioOutput> make_alsa_output(const AudioConfig& config) {
  return std::make_unique<AlsaOutput>(config);
}

}  // namespace harker::platform
