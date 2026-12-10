// Measures the audio clock of a backend.
//
// Plays silence for a few seconds and compares the position the backend
// reports with the host clock. The game judges input against that position, so
// what matters is not one reading but how the readings move:
//
//   rate     frames reported per second of host time; the sample rate if the
//            backend's clock is right
//   jitter   how far each reading is from the straight line through all of
//            them; this is what SongClock smooths out
//
// A backend that reports a position which runs at the wrong rate, or in jumps,
// shows up here without needing ears.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "core/mixer.hpp"
#include "core/song_clock.hpp"
#include "platform/audio_output.hpp"
#include "platform/host_time.hpp"

namespace {

using namespace harker;
using namespace harker::platform;

constexpr int kSampleRate = 48000;
constexpr int kChannels = 2;

struct Reading {
  std::int64_t frames = 0;
  std::int64_t host_ns = 0;
};

void render_silence(void* ctx, float* out, std::size_t frames) noexcept {
  static_cast<Mixer*>(ctx)->render(out, frames);
}

}  // namespace

int main(int argc, char** argv) {
  std::string backend = "auto";
  std::string target;
  int seconds = 5;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--help" || arg == "-h") {
      std::printf("usage: %s [--backend NAME] [--audio-target NAME] [--seconds N]\n", argv[0]);
      return 0;
    }
    if (i + 1 >= argc) {
      std::fprintf(stderr, "missing value for %s\n", arg.c_str());
      return 2;
    }
    const std::string value = argv[++i];
    if (arg == "--backend") {
      backend = value;
    } else if (arg == "--audio-target") {
      target = value;
    } else if (arg == "--seconds") {
      seconds = std::atoi(value.c_str());
    } else {
      std::fprintf(stderr, "unknown option %s\n", arg.c_str());
      return 2;
    }
  }

  Mixer mixer(kSampleRate, kChannels);  // no music and no samples: silence
  AudioConfig config;
  config.sample_rate = kSampleRate;
  config.channels = kChannels;
  config.render = &render_silence;
  config.ctx = &mixer;
  config.target = target;

  std::string error;
  std::unique_ptr<AudioOutput> audio = make_audio_output(config, backend, &error);
  if (audio == nullptr) {
    std::fprintf(stderr, "audio: %s\n", error.c_str());
    return 1;
  }
  std::printf("backend %s, %d Hz, listening for %d s\n", audio->name(), kSampleRate, seconds);
  const std::int64_t started_ns = host_now_ns();

  std::vector<Reading> readings;
  Reading last{};
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
  while (std::chrono::steady_clock::now() < deadline) {
    const ClockSample sample = audio->clock();
    if (sample.host_ns > 0 && (sample.host_ns != last.host_ns || sample.frames != last.frames)) {
      last = Reading{sample.frames, sample.host_ns};
      readings.push_back(last);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  audio->stop();

  if (readings.size() < 2) {
    std::fprintf(stderr, "the backend reported %zu readings; not enough to measure\n",
                 readings.size());
    return 1;
  }

  // Least-squares line through the readings, in doubles relative to the first.
  const double t0 = static_cast<double>(readings.front().host_ns);
  const double f0 = static_cast<double>(readings.front().frames);
  double sum_t = 0.0;
  double sum_f = 0.0;
  double sum_tt = 0.0;
  double sum_tf = 0.0;
  for (const Reading& r : readings) {
    const double t = static_cast<double>(r.host_ns) - t0;
    const double f = static_cast<double>(r.frames) - f0;
    sum_t += t;
    sum_f += f;
    sum_tt += t * t;
    sum_tf += t * f;
  }
  const double n = static_cast<double>(readings.size());
  const double slope = (n * sum_tf - sum_t * sum_f) / (n * sum_tt - sum_t * sum_t);
  const double intercept = (sum_f - slope * sum_t) / n;

  double sum_abs = 0.0;
  double sum_sq = 0.0;
  double worst = 0.0;
  for (const Reading& r : readings) {
    const double t = static_cast<double>(r.host_ns) - t0;
    const double residual_us =
        (static_cast<double>(r.frames) - f0 - (slope * t + intercept)) * 1e6 / kSampleRate;
    sum_abs += std::fabs(residual_us);
    sum_sq += residual_us * residual_us;
    if (std::fabs(residual_us) > worst) worst = std::fabs(residual_us);
  }

  const double span_s = static_cast<double>(readings.back().host_ns - readings.front().host_ns) / 1e9;
  std::printf("readings  %zu over %.2f s (one every %.1f ms)\n", readings.size(), span_s,
              span_s * 1000.0 / (n - 1.0));
  std::printf("rate      %.3f frames/s of host time  (expected %d)\n", slope * 1e9, kSampleRate);
  std::printf("jitter    mean %.1f us, rms %.1f us, max %.1f us\n", sum_abs / n,
              std::sqrt(sum_sq / n), worst);
  std::printf("start     first reading %lld frames, %.1f ms after the stream started\n",
              static_cast<long long>(readings.front().frames),
              static_cast<double>(readings.front().host_ns - started_ns) / 1e6);
  return 0;
}
