#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include "platform/audio_backends.hpp"
#include "platform/host_time.hpp"

namespace harker::platform {
namespace {

// Renders into a buffer nobody hears and reports a clock that advances at
// exactly the sample rate against the host clock. It lets the game run on a
// machine with no sound hardware and makes automated runs deterministic.
class NullOutput final : public AudioOutput {
 public:
  explicit NullOutput(const AudioConfig& config) : config_(config) {}

  ~NullOutput() override { stop(); }

  bool start() override {
    if (running_.exchange(true)) return true;
    thread_ = std::thread([this] { run(); });
    return true;
  }

  void stop() override {
    if (!running_.exchange(false)) return;
    if (thread_.joinable()) thread_.join();
  }

  ClockSample clock() const override { return mailbox_.read(); }
  const char* name() const override { return "null"; }
  const std::string& last_error() const override { return error_; }

 private:
  void run() {
    const std::int64_t rate = config_.sample_rate > 0 ? config_.sample_rate : 48000;
    const std::int64_t channels = config_.channels > 0 ? config_.channels : 2;
    const std::int64_t period = std::max<std::int64_t>(rate / 100, 1);  // 10 ms
    const auto period_time = std::chrono::nanoseconds(period * 1'000'000'000 / rate);

    std::vector<float> buffer(static_cast<std::size_t>(period * channels));
    auto deadline = std::chrono::steady_clock::now() + period_time;

    while (running_.load(std::memory_order_relaxed)) {
      // Pace against absolute deadlines so the average rate stays exact, and
      // remember how late this thread woke up: a reading that carries the
      // deadline instead of the wake-up time does not inherit that lateness.
      std::this_thread::sleep_until(deadline);
      const std::int64_t host = host_now_ns();
      const auto woke = std::chrono::steady_clock::now();
      const std::int64_t late_ns = std::max<std::int64_t>(
          0, std::chrono::duration_cast<std::chrono::nanoseconds>(woke - deadline).count());

      config_.render(config_.ctx, buffer.data(), static_cast<std::size_t>(period));

      // One period of latency, like a real device: what was rendered in the
      // previous period is what the listener hears now.
      ClockSample sample;
      sample.frames = frames_;
      sample.host_ns = host - late_ns;
      sample.rate = rate;
      mailbox_.publish(sample);
      frames_ += period;

      deadline += period_time;
      if (deadline < woke - 10 * period_time) deadline = woke + period_time;
    }
  }

  AudioConfig config_;
  ClockMailbox mailbox_;
  std::atomic<bool> running_{false};
  std::thread thread_;
  std::string error_;
  // Kept across stop()/start() so the clock goes on from where it paused
  // instead of restarting at zero (which freezes the song clock at the pause
  // point while the music plays on).
  std::int64_t frames_ = 0;
};

}  // namespace

std::unique_ptr<AudioOutput> make_null_output(const AudioConfig& config) {
  return std::make_unique<NullOutput>(config);
}

}  // namespace harker::platform
