#include "core/mixer.hpp"

namespace harker {

Mixer::Mixer(int sample_rate, int channels)
    : sample_rate_(sample_rate), channels_(channels > 0 ? channels : 1) {}

void Mixer::set_music(const float* samples, std::size_t frames) {
  music_ = samples;
  music_frames_ = frames;
  music_pos_ = 0;
}

int Mixer::add_sample(const float* samples, std::size_t frames) {
  samples_.push_back(samples);
  sample_frames_.push_back(frames);
  return static_cast<int>(samples_.size() - 1);
}

void Mixer::trigger(int sample, float gain) noexcept {
  triggers_.try_push(Trigger{sample, gain});
}

void Mixer::render(float* out, std::size_t frames) noexcept {
  Trigger t{};
  while (triggers_.try_pop(t)) {
    if (t.sample < 0 || static_cast<std::size_t>(t.sample) >= samples_.size()) continue;
    Voice* free_voice = nullptr;
    for (Voice& v : voices_) {
      if (!v.active()) {
        free_voice = &v;
        break;
      }
    }
    if (free_voice == nullptr) {
      dropped_triggers_.fetch_add(1, std::memory_order_relaxed);
      continue;
    }
    free_voice->data = samples_[static_cast<std::size_t>(t.sample)];
    free_voice->frames = sample_frames_[static_cast<std::size_t>(t.sample)];
    free_voice->pos = 0;
    free_voice->gain = t.gain;
  }

  const float master = master_gain_.load(std::memory_order_relaxed);
  const float music_gain = music_gain_.load(std::memory_order_relaxed);
  const float sample_gain = sample_gain_.load(std::memory_order_relaxed);
  const std::size_t channels = static_cast<std::size_t>(channels_);
  for (std::size_t i = 0; i < frames; ++i) {
    float s = 0.0f;
    if (music_pos_ < music_frames_) s += music_[music_pos_++] * music_gain;
    for (Voice& v : voices_) {
      if (v.active()) s += v.data[v.pos++] * v.gain * sample_gain;
    }
    s *= master;
    s = s > 1.0f ? 1.0f : (s < -1.0f ? -1.0f : s);
    for (std::size_t c = 0; c < channels; ++c) out[i * channels + c] = s;
  }

  std::uint32_t active = 0;
  for (const Voice& v : voices_) {
    if (v.active()) ++active;
  }
  active_voices_.store(active, std::memory_order_relaxed);
  frames_rendered_.fetch_add(static_cast<std::int64_t>(frames), std::memory_order_relaxed);
}

Mixer::Stats Mixer::stats() const noexcept {
  Stats s;
  s.frames_rendered = frames_rendered_.load(std::memory_order_relaxed);
  s.active_voices = active_voices_.load(std::memory_order_relaxed);
  s.dropped_triggers = dropped_triggers_.load(std::memory_order_relaxed);
  return s;
}

}  // namespace harker
