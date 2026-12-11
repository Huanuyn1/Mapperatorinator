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

// The keys are mixed on top of the music, which may already be loud. Below
// the knee the sum is left alone; above it, it is bent towards 1 instead of
// being cut off, so that a chord over a loud passage distorts less.
float soft_clip(float x) {
  constexpr float kKnee = 0.6f;
  const float size = std::fabs(x);
  if (size <= kKnee) return x;
  const float bent = kKnee + (1.0f - kKnee) * std::tanh((size - kKnee) / (1.0f - kKnee));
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

void KeySound::set_hit_sample(const float* samples, std::size_t frames) {
  hit_ = samples;
  hit_frames_ = frames;
}

void KeySound::set_plain(bool plain) { plain_ = plain; }

float KeySound::lane_cents(int lane) const {
  if (lanes_ <= 1) return 0.0f;
  return kLaneCents * (2.0f * static_cast<float>(lane) / static_cast<float>(lanes_ - 1) - 1.0f);
}

void KeySound::push(const Trigger& trigger) noexcept {
  if (!triggers_.try_push(trigger)) dropped_.fetch_add(1, std::memory_order_relaxed);
}

void KeySound::press(int lane, bool on_note, SongTime at) noexcept {
  if (lane < 0 || lane >= lanes_) return;
  const std::size_t l = static_cast<std::size_t>(lane);
  if (plain_) {
    push(Trigger{static_cast<std::int8_t>(lane), Kind::Press, 1.0f, 0.0f});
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
  // up to more than the first one and a bit.
  const float together = chord_keys_ == 1 ? 1.0f : kChordGain;
  const float gain = together * (on_note ? 1.0f : kEmptyGain);
  const float cents = lane_cents(lane) + (alternate_[l] ? kAlternateCents : -kAlternateCents);
  alternate_[l] = !alternate_[l];
  push(Trigger{static_cast<std::int8_t>(lane), Kind::Press, gain, cents});
  if (on_note) {
    push(Trigger{static_cast<std::int8_t>(lane), Kind::Hit, kHitGain * together, cents});
  }
}

void KeySound::release(int lane, bool completed, SongTime at) noexcept {
  (void)at;
  if (lane < 0 || lane >= lanes_) return;
  down_[static_cast<std::size_t>(lane)] = false;
  if (completed && !plain_) {
    push(Trigger{static_cast<std::int8_t>(lane), Kind::Release, kReleaseGain, kReleaseCents});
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
    const bool hit = t.kind == Kind::Hit;
    const float* data = hit ? hit_ : press_;
    const std::size_t count = hit ? hit_frames_ : press_frames_;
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
                     master_gain_.load(std::memory_order_relaxed);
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
    left = soft_clip(left * gain);
    right = soft_clip(right * gain);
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
