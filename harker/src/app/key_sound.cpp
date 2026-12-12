#include "app/key_sound.hpp"

#include <algorithm>
#include <cmath>

namespace harker::app {
namespace {

constexpr float kPi = 3.14159265358979323846f;

// How far the outer lanes sit to either side: 0 is the middle, 1 is one ear.
// 0.6 leaves a little of every key in both ears.
constexpr float kPanSpread = 0.6f;

constexpr float kMonoDownmix = 0.70710678f;

// The limiter's curve: below the knee the sum is left alone; above it, it is
// bent towards 1 instead of being cut off, so that a chord over a loud
// passage distorts less.
float bend(float x) {
  const float size = std::fabs(x);
  if (size <= KeySound::kKnee) return x;
  const float room = 1.0f - KeySound::kKnee;
  const float bent = KeySound::kKnee + room * std::tanh((size - KeySound::kKnee) / room);
  return x < 0.0f ? -bent : bent;
}

// Constant power: the loudness does not change as a lane moves.
void pan_gains(int lane, int lanes, float* left, float* right) {
  float pan = 0.0f;
  if (lanes > 1 && lane >= 0 && lane < lanes) {
    pan = kPanSpread * (2.0f * static_cast<float>(lane) / static_cast<float>(lanes - 1) - 1.0f);
  }
  const float angle = (pan + 1.0f) * 0.25f * kPi;
  *left = std::cos(angle);
  *right = std::sin(angle);
}

}  // namespace

KeySound::KeySound(int sample_rate, int channels, int lanes)
    : sample_rate_(sample_rate > 0 ? sample_rate : 48000),
      channels_(channels > 0 ? channels : 1),
      lanes_(std::clamp(lanes, 1, static_cast<int>(kGameLanes))) {
  fade_step_ = 1.0f / (static_cast<float>(sample_rate_) * kCutSeconds);
}

void KeySound::set_press_sample(const float* samples, std::size_t frames) {
  press_ = samples;
  press_frames_ = frames;
}

void KeySound::set_end_sample(const float* samples, std::size_t frames) {
  end_ = samples;
  end_frames_ = frames;
}

void KeySound::set_bright_sample(const float* samples, std::size_t frames) {
  bright_ = samples;
  bright_frames_ = frames;
}

void KeySound::set_plain(bool plain) { plain_ = plain; }

void KeySound::limit(float* samples, std::size_t count) noexcept {
  for (std::size_t i = 0; i < count; ++i) samples[i] = bend(samples[i]);
}

float KeySound::lane_cents(int lane) const {
  if (lanes_ <= 1) return 0.0f;
  return kLaneCents * (2.0f * static_cast<float>(lane) / static_cast<float>(lanes_ - 1) - 1.0f);
}

void KeySound::push(const Trigger& trigger) noexcept {
  if (!triggers_.try_push(trigger)) dropped_.fetch_add(1, std::memory_order_relaxed);
}

KeySound::Sample KeySound::sample_at(const float* music, std::size_t frames, int sample_rate,
                                      SongTime at, std::size_t length) noexcept {
  Sample sample;
  if (music == nullptr || frames == 0 || sample_rate <= 0 || at <= 0 || length < 2) return sample;
  const double position = static_cast<double>(at) * static_cast<double>(sample_rate) / 1e6;
  if (position >= static_cast<double>(frames) - 1.0) return sample;
  const std::size_t start = static_cast<std::size_t>(position);
  const std::size_t count = std::min(length, frames - start);
  // A piece of silence is no piece of music: the key keeps its own sound.
  float loudest = 0.0f;
  for (std::size_t i = 0; i < count; ++i) loudest = std::max(loudest, std::fabs(music[start + i]));
  if (loudest < 0.002f) return sample;
  sample.data = music + start;
  sample.frames = count;
  return sample;
}

void KeySound::press(int lane, SongTime at) noexcept { press(lane, at, Tone{}); }

void KeySound::press(int lane, SongTime at, Tone tone) noexcept { press(lane, at, tone, Sample{}); }

void KeySound::press(int lane, SongTime at, Tone tone, Sample sample) noexcept {
  if (lane < 0 || lane >= lanes_) return;
  const std::size_t l = static_cast<std::size_t>(lane);
  if (plain_) {
    push(Trigger{static_cast<std::int8_t>(lane), Kind::Press, 1.0f, 0.0f, press_, press_frames_});
    return;
  }
  // A key that is already down cannot go down again: that is the switch
  // bouncing, not a second press.
  if (down_[l]) return;
  down_[l] = true;

  // Keys close together are one chord; a chord that has gone on too long is
  // a new one.
  const bool in_chord = chord_keys_ > 0 && at >= last_press_at_ && at - last_press_at_ <= kChordWindow &&
                        at >= chord_first_ && at - chord_first_ <= kChordSpan;
  chord_keys_ = in_chord ? chord_keys_ + 1 : 1;
  if (!in_chord) chord_first_ = at;
  last_press_at_ = at;

  // The keys of a chord are told apart by their pitch and kept from adding
  // up to much more than the first one. The melody shifts them all together,
  // and makes them all louder or quieter together.
  const float gain = (chord_keys_ == 1 ? 1.0f : kChordGain) * tone.gain;
  const float cents =
      lane_cents(lane) + (alternate_[l] ? kAlternateCents : -kAlternateCents) + tone.cents;
  alternate_[l] = !alternate_[l];
  // The body of the key: a piece of the music, if there is one to play,
  // and the key's own sound otherwise.
  const bool has_sample = sample.data != nullptr && sample.frames > 1;
  // The sharp layer that takes the body's place when the music asks for it:
  // the key changes its character with the song.
  const float bright = std::clamp(tone.bright, 0.0f, 1.0f);
  const bool has_bright = bright > 0.0f && bright_ != nullptr && bright_frames_ > 1;
  push(Trigger{static_cast<std::int8_t>(lane), Kind::Press,
               gain * (has_bright ? 1.0f - kBrightFade * bright : 1.0f), cents,
               has_sample ? sample.data : press_, has_sample ? sample.frames : press_frames_});
  if (has_bright) {
    push(Trigger{static_cast<std::int8_t>(lane), Kind::Bright, gain * bright * kBrightGain, cents,
                 bright_, bright_frames_});
  }
}

void KeySound::release(int lane, bool completed, SongTime at) noexcept {
  release(lane, completed, at, Tone{});
}

void KeySound::release(int lane, bool completed, SongTime at, Tone tone) noexcept {
  (void)at;
  if (lane < 0 || lane >= lanes_) return;
  down_[static_cast<std::size_t>(lane)] = false;
  if (completed && !plain_) {
    push(Trigger{static_cast<std::int8_t>(lane), Kind::End, kEndGain * tone.gain, tone.cents, end_,
                 end_frames_});
  }
}

void KeySound::render(float* out, std::size_t frames) noexcept {
  Trigger t;
  while (triggers_.try_pop(t)) {
    // A press cuts whatever its own lane is still ringing: a fast run stays
    // crisp instead of piling up tails.
    if (t.kind == Kind::Press) {
      for (Voice& v : voices_) {
        if (v.active && v.lane == t.lane && v.fade <= 0.0f) v.fade = 1.0f;
      }
    }
    const float* data = t.data;
    const std::size_t count = t.frames;
    if (data == nullptr || count < 2) continue;
    Voice* voice = nullptr;
    for (Voice& v : voices_) {
      if (!v.active) {
        voice = &v;
        break;
      }
    }
    if (voice == nullptr) {
      // Every voice is busy. One that is already being cut gives way; if
      // none is, the new sound is dropped rather than a louder one stolen.
      for (Voice& v : voices_) {
        if (v.fade > 0.0f) {
          voice = &v;
          break;
        }
      }
      if (voice == nullptr) {
        dropped_.fetch_add(1, std::memory_order_relaxed);
        continue;
      }
    }
    float left = 1.0f;
    float right = 1.0f;
    pan_gains(t.lane, lanes_, &left, &right);
    voice->data = data;
    voice->frames = count;
    voice->pos = 0.0f;
    voice->rate = std::exp2(t.cents / 1200.0f);
    voice->left = left * t.gain;
    voice->right = right * t.gain;
    voice->fade = 0.0f;
    voice->lane = t.lane;
    voice->active = true;
    started_.fetch_add(1, std::memory_order_relaxed);
  }

  bool any = false;
  for (const Voice& v : voices_) {
    if (v.active) {
      any = true;
      break;
    }
  }
  if (!any) {
    active_.store(0, std::memory_order_relaxed);
    return;
  }

  const float gain = sample_gain_.load(std::memory_order_relaxed) *
                     master_gain_.load(std::memory_order_relaxed) * (plain_ ? 1.0f : kMakeup);
  const std::size_t channels = static_cast<std::size_t>(channels_);
  for (std::size_t i = 0; i < frames; ++i) {
    float left = 0.0f;
    float right = 0.0f;
    for (Voice& v : voices_) {
      if (!v.active) continue;
      // The sample at `pos`, read between two frames: the pitch is the rate.
      const std::size_t at = static_cast<std::size_t>(v.pos);
      const float s = v.data[at] + (v.data[at + 1] - v.data[at]) * (v.pos - static_cast<float>(at));
      v.pos += v.rate;
      if (v.pos >= static_cast<float>(v.frames - 1)) v.active = false;
      float level = 1.0f;
      if (v.fade > 0.0f) {
        level = v.fade;
        v.fade -= fade_step_;
        if (v.fade <= 0.0f) v.active = false;
      }
      left += s * v.left * level;
      right += s * v.right * level;
    }
    left = bend(left * gain);
    right = bend(right * gain);
    float* frame = out + i * channels;
    if (channels == 1) {
      frame[0] += (left + right) * kMonoDownmix;
    } else {
      frame[0] += left;
      frame[1] += right;
      for (std::size_t c = 2; c < channels; ++c) frame[c] += (left + right) * kMonoDownmix;
    }
  }

  std::uint32_t count = 0;
  for (const Voice& v : voices_) {
    if (v.active) ++count;
  }
  active_.store(count, std::memory_order_relaxed);
}

KeySound::Stats KeySound::stats() const noexcept {
  Stats s;
  s.voices_started = started_.load(std::memory_order_relaxed);
  s.voices_dropped = dropped_.load(std::memory_order_relaxed);
  s.voices = active_.load(std::memory_order_relaxed);
  return s;
}

}  // namespace harker::app
