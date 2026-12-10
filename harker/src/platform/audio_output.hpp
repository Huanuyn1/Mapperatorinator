#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/song_clock.hpp"

namespace harker::platform {

// Called on the audio thread for every period. `out` receives `frames`
// interleaved float samples. It must not allocate, lock or block.
using RenderFn = void (*)(void* ctx, float* out, std::size_t frames) noexcept;

struct AudioConfig {
  int sample_rate = 48000;
  int channels = 2;
  RenderFn render = nullptr;
  void* ctx = nullptr;
  std::string target;  // device or node name; empty means the system default
};

// A playback stream on one platform's native audio API.
//
// The stream's own clock is what the game follows: clock() reports how much of
// the stream the listener has heard and when, so input can be judged against
// the audio rather than against the frame timer.
class AudioOutput {
 public:
  virtual ~AudioOutput() = default;

  // Opens the device and starts calling the render function. On failure the
  // reason is in last_error().
  virtual bool start() = 0;
  virtual void stop() = 0;

  // The latest clock sample. Safe to call from any thread.
  virtual ClockSample clock() const = 0;

  virtual const char* name() const = 0;
  virtual const std::string& last_error() const = 0;
};

// Backends this build has, in the order "auto" tries them.
std::vector<std::string> available_audio_backends();

// `backend` is one of the names from available_audio_backends() or "auto".
// Returns nullptr and sets `error` on failure.
std::unique_ptr<AudioOutput> make_audio_output(const AudioConfig& config,
                                               const std::string& backend, std::string* error);

// Holds the latest ClockSample. The audio thread publishes, any thread reads,
// without locking.
//
// This is a seqlock, and a seqlock only works if the reader can tell that it
// did not read a half-written sample. On x86 the stores of a program come out
// in order, so a store-based seqlock looks fine there and the bug stays
// hidden. On a weakly ordered architecture -- ARM, and so Android, HarmonyOS
// and Linux on ARM -- they do not: the payload stores could become visible
// before the "a write is in progress" marker, and the three fields of the
// sample could be read from two different publishes.
//
// That matters here. The song clock uses the frames and the rate together to
// work out the playing position (core/song_clock.cpp), so a sample with the
// frames of one publish and the rate of another moves the clock.
//
// Everything is therefore sequentially consistent. The cost is a barrier per
// operation, and there is one publish per audio period and one read per frame,
// so it is not measurable.
class ClockMailbox {
 public:
  void publish(const ClockSample& sample) noexcept {
    const std::uint32_t seq = seq_.load(std::memory_order_relaxed);
    // Odd: a write is in progress.
    seq_.store(seq + 1, std::memory_order_seq_cst);
    frames_.store(sample.frames, std::memory_order_seq_cst);
    host_ns_.store(sample.host_ns, std::memory_order_seq_cst);
    rate_.store(sample.rate, std::memory_order_seq_cst);
    // Even: the sample is complete.
    seq_.store(seq + 2, std::memory_order_seq_cst);
  }

  ClockSample read() const noexcept {
    ClockSample sample;
    for (;;) {
      const std::uint32_t before = seq_.load(std::memory_order_seq_cst);
      if (before & 1u) continue;
      sample.frames = frames_.load(std::memory_order_seq_cst);
      sample.host_ns = host_ns_.load(std::memory_order_seq_cst);
      sample.rate = rate_.load(std::memory_order_seq_cst);
      const std::uint32_t after = seq_.load(std::memory_order_seq_cst);
      if (before == after) return sample;
    }
  }

 private:
  std::atomic<std::uint32_t> seq_{0};
  std::atomic<std::int64_t> frames_{0};
  std::atomic<std::int64_t> host_ns_{0};
  std::atomic<std::int64_t> rate_{0};
};

}  // namespace harker::platform
