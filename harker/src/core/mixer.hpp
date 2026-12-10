#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/ring_buffer.hpp"

namespace harker {

// Mixes the music track and one-shot hit sounds for the audio callback.
//
// Everything the callback touches is allocated before the stream starts, and
// the game thread talks to it only through a lock-free ring, so render() never
// allocates, locks or blocks.
class Mixer {
 public:
  static constexpr std::size_t kMaxVoices = 16;

  Mixer(int sample_rate, int channels);

  // --- Set up before the stream starts ---
  // Mono float PCM at the device sample rate. The caller keeps ownership; the
  // buffers must outlive the mixer and must not be modified afterwards.
  void set_music(const float* samples, std::size_t frames);
  // Registers a one-shot sound and returns its id for trigger().
  int add_sample(const float* samples, std::size_t frames);

  // --- Any thread ---
  // Starts a sound at the next callback. Does nothing if the queue is full.
  void trigger(int sample, float gain = 1.0f) noexcept;
  void set_master_gain(float gain) noexcept { master_gain_.store(gain, std::memory_order_relaxed); }
  // The volume of the music track and of the hit sounds, 0 to 1. The master
  // gain multiplies both.
  void set_music_gain(float gain) noexcept { music_gain_.store(gain, std::memory_order_relaxed); }
  void set_sample_gain(float gain) noexcept { sample_gain_.store(gain, std::memory_order_relaxed); }

  // --- Audio thread ---
  // Writes `frames` interleaved samples into `out`.
  void render(float* out, std::size_t frames) noexcept;

  struct Stats {
    std::int64_t frames_rendered = 0;
    std::uint32_t active_voices = 0;
    std::uint32_t dropped_triggers = 0;
  };
  Stats stats() const noexcept;

  int sample_rate() const { return sample_rate_; }
  int channels() const { return channels_; }

 private:
  struct Voice {
    const float* data = nullptr;
    std::size_t frames = 0;
    std::size_t pos = 0;
    float gain = 0.0f;
    bool active() const { return data != nullptr && pos < frames; }
  };
  struct Trigger {
    std::int32_t sample;
    float gain;
  };

  int sample_rate_;
  int channels_;

  const float* music_ = nullptr;
  std::size_t music_frames_ = 0;
  std::size_t music_pos_ = 0;  // audio thread only

  std::vector<const float*> samples_;
  std::vector<std::size_t> sample_frames_;

  SpscRing<Trigger, 64> triggers_;
  std::array<Voice, kMaxVoices> voices_{};  // audio thread only
  std::atomic<float> master_gain_{0.8f};
  std::atomic<float> music_gain_{1.0f};
  std::atomic<float> sample_gain_{1.0f};

  std::atomic<std::int64_t> frames_rendered_{0};
  std::atomic<std::uint32_t> active_voices_{0};
  std::atomic<std::uint32_t> dropped_triggers_{0};
};

}  // namespace harker
