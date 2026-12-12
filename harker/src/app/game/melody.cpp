#include "app/game/melody.hpp"

#include <algorithm>
#include <cmath>

namespace harker::app::game {
namespace {

// How far the pitch moves when the melody sits one band higher than the
// song's usual register. A band is a third of an octave, and this is less,
// so that the key wanders rather than screams.
constexpr float kCentsPerBand = 150.0f;
// The most the key may move either way.
constexpr float kCentsLimit = 700.0f;

// How far the music has to move before the key follows it. Without this the
// key would wobble between two notes of the scale, which sounds like the
// key is out of tune with itself.
constexpr float kHysteresis = 60.0f;

// How much of the sharp layer is mixed in, and how far the melody has to be
// above or below the song's register for that. Below the low end the key is
// only its round body; above the high end it has the crack on top.
constexpr float kBrightLow = 250.0f;
constexpr float kBrightSpan = 750.0f;

// The pentatonic scale: five steps of an octave, in cents. Every key lands
// on one of them, so the key never sounds like it is missing a note.
constexpr float kScale[5] = {0.0f, 200.0f, 400.0f, 700.0f, 900.0f};

// The nearest step of the scale to `cents`. The steps of the neighbouring
// octaves are candidates too: the scale has no step at 1200, so a value
// just below an octave must be able to fall on the octave itself.
float quantize(float cents) {
  float best = 0.0f;
  float gap = std::fabs(cents);
  for (int octave = -2; octave <= 2; ++octave) {
    for (const float step : kScale) {
      const float candidate = static_cast<float>(octave) * 1200.0f + step;
      const float distance = std::fabs(cents - candidate);
      if (distance < gap) {
        gap = distance;
        best = candidate;
      }
    }
  }
  return best;
}

// How loud the key is when the song is silent, and how much louder it gets
// when the song is loud. The reference is the loudness of a well mastered
// track, so most songs sit around the middle of the range.
constexpr float kQuietGain = 0.70f;
constexpr float kLoudGain = 0.60f;
constexpr float kLoudReference = 0.45f;

}  // namespace

void Melody::update(const Spectrum& spectrum) {
  // How high the melody is now, compared with where this song usually sits.
  // The song's own register is remembered slowly, so what is left is the
  // melody's own motion: a line that rises lifts the key with it.
  const float height = spectrum.melody_height();
  const float home = spectrum.melody_home();
  const float raw = std::clamp((height - home) * kCentsPerBand, -kCentsLimit, kCentsLimit);
  const float target = quantize(raw);
  if (!pitched_) {
    cents_ = target;
    pitched_ = true;
  } else if (target != cents_) {
    // The key only follows when the music has really moved past the middle
    // between the two notes of the scale.
    const float to_current = std::fabs(raw - cents_);
    const float to_target = std::fabs(raw - target);
    if (to_current > to_target + kHysteresis) cents_ = target;
  }
  tone_.cents = cents_;

  // How much of the sharp layer there is: the melody's own motion decides,
  // so that a rising line both lifts the key and sharpens it, and a falling
  // one makes it rounder again.
  tone_.bright = std::clamp((raw + kBrightLow) / kBrightSpan, 0.0f, 1.0f);

  // How loud the song is, and so how loud the key is.
  const float loud = std::clamp(spectrum.rms() / kLoudReference, 0.0f, 1.0f);
  tone_.gain = kQuietGain + kLoudGain * loud;
}

}  // namespace harker::app::game
