#include "app/audio_assets.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace harker::app {
namespace {

constexpr float kPi = 3.14159265358979323846f;

std::vector<float> make_tick(int sample_rate, float frequency, float seconds, float decay,
                             float gain) {
  const std::size_t frames = static_cast<std::size_t>(seconds * static_cast<float>(sample_rate));
  std::vector<float> out(frames);
  for (std::size_t i = 0; i < frames; ++i) {
    const float t = static_cast<float>(i) / static_cast<float>(sample_rate);
    out[i] = gain * std::sin(2.0f * kPi * frequency * t) * std::exp(-t / decay);
  }
  return out;
}

// Adds `tick` at `at_us` into `track`, mixing with what is already there.
void place(std::vector<float>& track, const std::vector<float>& tick, SongTime at_us,
           int sample_rate) {
  const std::size_t start = static_cast<std::size_t>(at_us * sample_rate / kMicrosPerSecond);
  if (start >= track.size()) return;
  const std::size_t count = std::min(tick.size(), track.size() - start);
  for (std::size_t i = 0; i < count; ++i) track[start + i] += tick[i];
}

}  // namespace

std::vector<float> make_click(int sample_rate) {
  // A key press, as a short dry tick: a few milliseconds of noise in a band
  // around 3 kHz for the click, a woody knock that drops from 620 Hz to
  // 480 Hz, and a little weight under it. It replaced a 1400 Hz sine burst,
  // which is a beep and grates when it comes several times a second.
  const float seconds = 0.05f;
  const std::size_t frames = static_cast<std::size_t>(seconds * static_cast<float>(sample_rate));
  std::vector<float> out(frames);
  const float rate = static_cast<float>(sample_rate);
  // The noise is the same on every run: a fixed linear congruential sequence.
  std::uint32_t seed = 0x2545F491u;
  // One-pole filters make the band: the high-pass keeps it from rumbling,
  // two low-passes in a row keep it from hissing.
  const float low_pass = 1.0f - std::exp(-2.0f * kPi * 4500.0f / rate);
  const float high_pass = 1.0f - std::exp(-2.0f * kPi * 1500.0f / rate);
  float low = 0.0f;
  float lower = 0.0f;
  float high = 0.0f;
  float knock_phase = 0.0f;
  float weight_phase = 0.0f;
  float peak = 0.0f;
  for (std::size_t i = 0; i < frames; ++i) {
    const float t = static_cast<float>(i) / rate;
    seed = seed * 1664525u + 1013904223u;
    const float noise = static_cast<float>(seed >> 8) / 8388608.0f - 1.0f;
    low += low_pass * (noise - low);
    lower += low_pass * (low - lower);
    high += high_pass * (lower - high);
    const float click = 2.4f * (lower - high) * std::exp(-t / 0.004f);
    knock_phase += 2.0f * kPi * (480.0f + 140.0f * std::exp(-t / 0.006f)) / rate;
    const float knock = 0.32f * std::sin(knock_phase) * std::exp(-t / 0.009f);
    weight_phase += 2.0f * kPi * (150.0f + 70.0f * std::exp(-t / 0.008f)) / rate;
    const float weight = 0.14f * std::sin(weight_phase) * std::exp(-t / 0.009f);
    out[i] = click + knock + weight;
    peak = std::max(peak, std::fabs(out[i]));
  }
  // The same loudness whatever the sample rate: the loudest sample is 0.5.
  const float scale = peak > 0.0f ? 0.5f / peak : 0.0f;
  // The last few milliseconds fade out, so the sound ends at zero.
  const std::size_t fade = static_cast<std::size_t>(0.006f * rate);
  for (std::size_t i = 0; i < frames; ++i) {
    const std::size_t left = frames - 1 - i;
    out[i] *= scale * (left < fade ? static_cast<float>(left) / static_cast<float>(fade) : 1.0f);
  }
  return out;
}

std::vector<float> make_chime(int sample_rate) {
  // A5 then E6, the second note starting as the first is fading.
  const float rate = static_cast<float>(sample_rate);
  const float notes[2] = {880.0f, 1318.5f};
  const float starts[2] = {0.0f, 0.07f};
  const float lengths[2] = {0.10f, 0.16f};
  std::vector<float> out(static_cast<std::size_t>(0.23f * rate));
  for (int note = 0; note < 2; ++note) {
    const std::size_t first = static_cast<std::size_t>(starts[note] * rate);
    const std::size_t count = static_cast<std::size_t>(lengths[note] * rate);
    for (std::size_t i = 0; i < count && first + i < out.size(); ++i) {
      const float t = static_cast<float>(i) / rate;
      // Three milliseconds to rise, so that it does not click.
      const float attack = std::min(t / 0.003f, 1.0f);
      out[first + i] += 0.4f * attack * std::sin(2.0f * kPi * notes[note] * t) * std::exp(-t / 0.05f);
    }
  }
  return out;
}

std::vector<float> make_tick(int sample_rate) {
  return make_tick(sample_rate, 1000.0f, 0.04f, 0.010f, 0.4f);
}

std::vector<float> make_note_ticks(const Chart& chart, int sample_rate) {
  const std::size_t frames = static_cast<std::size_t>(
      (chart.last_time() + kMicrosPerSecond) * sample_rate / kMicrosPerSecond);
  std::vector<float> track(frames, 0.0f);
  const std::vector<float> tick = make_tick(sample_rate, 900.0f, 0.03f, 0.006f, 0.3f);
  for (const Note& note : chart.notes) place(track, tick, note.time, sample_rate);
  return track;
}

std::vector<float> make_metronome(SongTime duration, SongTime beat, int sample_rate) {
  const std::size_t frames =
      static_cast<std::size_t>(duration * sample_rate / kMicrosPerSecond);
  std::vector<float> track(frames, 0.0f);

  // A kick: a sine whose pitch falls from 120 Hz to 50 Hz while it decays.
  const float seconds = 0.18f;
  const std::size_t kick_frames = static_cast<std::size_t>(seconds * static_cast<float>(sample_rate));
  std::vector<float> kick(kick_frames);
  float phase = 0.0f;
  for (std::size_t i = 0; i < kick_frames; ++i) {
    const float t = static_cast<float>(i) / static_cast<float>(sample_rate);
    const float frequency = 50.0f + 70.0f * std::exp(-t / 0.03f);
    phase += 2.0f * kPi * frequency / static_cast<float>(sample_rate);
    kick[i] = 0.5f * std::sin(phase) * std::exp(-t / 0.07f);
  }
  for (SongTime t = 0; t < duration; t += beat) place(track, kick, t, sample_rate);
  return track;
}

}  // namespace harker::app
