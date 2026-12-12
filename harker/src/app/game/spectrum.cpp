#include "app/game/spectrum.hpp"

#include <algorithm>
#include <cmath>

namespace harker::app::game {
namespace {

constexpr float kPi = 3.14159265358979323846f;

// What a band reads when it is full. A sine of amplitude 1 fills one band
// with about 1.2; music is quieter than that in every band at once.
constexpr float kGain = 1.5f;

// The bands, in hertz.
constexpr float kBassLow = 40.0f;
constexpr float kBassHigh = 160.0f;
constexpr float kMidHigh = 2000.0f;
constexpr float kTrebleHigh = 12000.0f;

// The narrow bands run from the bottom of the bass to the top of the treble,
// each one a fixed share higher than the one before: 40 Hz, then 51, 66, ...
constexpr float kBandLow = kBassLow;
constexpr float kBandRatio = kTrebleHigh / kBassLow;
// How long a narrow band takes to fall to a third of itself; the bass rings
// a little longer than the treble.
constexpr float kBandFall = 0.16f;
constexpr float kBandFallSpread = 0.08f;

// How long a level takes to fall to a third of itself once the music is
// quiet: the bass rings longest, the treble is gone first.
constexpr float kBassFall = 0.22f;
constexpr float kMidFall = 0.18f;
constexpr float kTrebleFall = 0.12f;
constexpr float kRmsFall = 0.20f;

// How fast the height of the melody follows the music, and how slowly the
// song's own register is remembered. The height comes up in a moment, so
// that a drum is not read as the melody, and falls slowly.
constexpr float kHeightRise = 0.08f;
constexpr float kHeightFall = 0.30f;
constexpr float kHomeFall = 8.0f;
// How loud a band has to be before it counts as the melody.
constexpr float kMelodyFloor = 0.04f;

// The envelope: a level rises at once and falls with a time constant.
float follow(float now, float target, float dt, float seconds) {
  return std::max(target, now * std::exp(-dt / seconds));
}

// A level that follows its target both ways, slowly: the register of the
// song moves with the music, but not with its notes.
float drift(float now, float target, float dt, float seconds) {
  const float share = 1.0f - std::exp(-dt / seconds);
  return now + (target - now) * share;
}

// The height of the melody: up in a moment, down slowly.
float height_follow(float now, float target, float dt) {
  const float share = target > now ? 1.0f - std::exp(-dt / kHeightRise)
                                   : 1.0f - std::exp(-dt / kHeightFall);
  return now + (target - now) * share;
}

}  // namespace

Spectrum::Spectrum() {
  for (std::size_t i = 0; i < kWindow; ++i) {
    window_[i] = 0.5f - 0.5f * std::cos(2.0f * kPi * static_cast<float>(i) /
                                        static_cast<float>(kWindow - 1));
  }
  // The twiddles of every stage, one after the other: a stage of length
  // `len` uses `len / 2` of them, starting where the stage before it ended.
  for (std::size_t len = 2, at = 0; len <= kWindow; len <<= 1) {
    for (std::size_t k = 0; k < len / 2; ++k, ++at) {
      const float angle = -2.0f * kPi * static_cast<float>(k) / static_cast<float>(len);
      cos_[at] = std::cos(angle);
      sin_[at] = std::sin(angle);
    }
  }
  unsigned bits = 0;
  while ((std::size_t{1} << bits) < kWindow) ++bits;
  for (std::size_t i = 0; i < kWindow; ++i) {
    std::size_t reversed = 0;
    for (unsigned b = 0; b < bits; ++b) {
      if (i & (std::size_t{1} << b)) reversed |= std::size_t{1} << (bits - 1 - b);
    }
    reverse_[i] = static_cast<std::uint16_t>(reversed);
  }
}

void Spectrum::reset() {
  bass_ = 0.0f;
  mid_ = 0.0f;
  treble_ = 0.0f;
  rms_ = 0.0f;
  bands_.fill(0.0f);
  height_ = 0.0f;
  home_ = 0.0f;
  home_set_ = false;
}

void Spectrum::transform(float* re, float* im) const {
  for (std::size_t i = 0; i < kWindow; ++i) {
    const std::size_t j = reverse_[i];
    if (i < j) {
      std::swap(re[i], re[j]);
      std::swap(im[i], im[j]);
    }
  }
  for (std::size_t len = 2, at = 0; len <= kWindow; len <<= 1) {
    const std::size_t half = len / 2;
    for (std::size_t i = 0; i < kWindow; i += len) {
      for (std::size_t k = 0; k < half; ++k) {
        const float wr = cos_[at + k];
        const float wi = sin_[at + k];
        const std::size_t a = i + k;
        const std::size_t b = a + half;
        const float xr = re[b] * wr - im[b] * wi;
        const float xi = re[b] * wi + im[b] * wr;
        re[b] = re[a] - xr;
        im[b] = im[a] - xi;
        re[a] += xr;
        im[a] += xi;
      }
    }
    at += half;
  }
}

void Spectrum::update(const float* samples, std::size_t frames, int sample_rate, SongTime song_now,
                      float dt) {
  dt = std::clamp(dt, 0.0f, 0.25f);
  // Where the song is, in samples. Before it has started there is nothing to
  // read: a guide track or a note tick at the very beginning is not the song.
  const double position = static_cast<double>(song_now) * static_cast<double>(sample_rate) / 1e6;
  if (samples == nullptr || frames == 0 || sample_rate <= 0 || position < 64.0) {
    bass_ = follow(bass_, 0.0f, dt, kBassFall);
    mid_ = follow(mid_, 0.0f, dt, kMidFall);
    treble_ = follow(treble_, 0.0f, dt, kTrebleFall);
    rms_ = follow(rms_, 0.0f, dt, kRmsFall);
    for (std::size_t b = 0; b < kBands; ++b) {
      const float share = static_cast<float>(b) / static_cast<float>(kBands - 1);
      bands_[b] = follow(bands_[b], 0.0f, dt, kBandFall - kBandFallSpread * share);
    }
    // With no music there is no melody: the height drifts back to the
    // register of the song, and stays there.
    if (home_set_) height_ = height_follow(height_, home_, dt);
    return;
  }

  const std::size_t end = std::min(static_cast<std::size_t>(position), frames);
  // The sample `back` places before the end, or silence where the track has
  // not begun.
  const auto at = [samples, end](std::size_t back) { return back <= end ? samples[end - back] : 0.0f; };

  float square = 0.0f;
  for (std::size_t i = 0; i < kWindow; ++i) {
    const float s = at(kWindow - i);
    re_[i] = s * window_[i];
    im_[i] = 0.0f;
    square += s * s;
  }
  transform(re_.data(), im_.data());

  // The level of a band is its whole energy, so that one tone reads the same
  // wherever it is. A Hann window puts a sine's amplitude at `kWindow / 4`.
  const float hz = static_cast<float>(sample_rate) / static_cast<float>(kWindow);
  const auto band = [&](float low, float high) {
    const std::size_t first = static_cast<std::size_t>(std::ceil(low / hz));
    const std::size_t last = std::min(static_cast<std::size_t>(high / hz), kWindow / 2 - 1);
    float energy = 0.0f;
    for (std::size_t k = first; k <= last; ++k) energy += re_[k] * re_[k] + im_[k] * im_[k];
    const float level = std::sqrt(energy) / (static_cast<float>(kWindow) / 4.0f);
    return std::clamp(level * kGain, 0.0f, 1.0f);
  };
  const float bass = band(kBassLow, kBassHigh);
  const float mid = band(kBassHigh, kMidHigh);
  const float treble = band(kMidHigh, kTrebleHigh);
  const float rms = std::clamp(std::sqrt(square / static_cast<float>(kWindow)) * kGain, 0.0f, 1.0f);

  bass_ = follow(bass_, bass, dt, kBassFall);
  mid_ = follow(mid_, mid, dt, kMidFall);
  treble_ = follow(treble_, treble, dt, kTrebleFall);
  rms_ = follow(rms_, rms, dt, kRmsFall);
  // The same spectrum in narrow bands, for the rays of the visualizer.
  for (std::size_t b = 0; b < kBands; ++b) {
    const float share = static_cast<float>(b) / static_cast<float>(kBands - 1);
    const float low = kBandLow * std::pow(kBandRatio, static_cast<float>(b) / static_cast<float>(kBands));
    const float high =
        kBandLow * std::pow(kBandRatio, static_cast<float>(b + 1) / static_cast<float>(kBands));
    bands_[b] = follow(bands_[b], band(low, high), dt, kBandFall - kBandFallSpread * share);
  }

  // Where the melody sits: the middle of the energy between 200 Hz and 4 kHz.
  // The bands are weighted by the square of their level, so that the peak of
  // the melody counts and the leakage of the window into the quiet bands does
  // not: a plain weighted middle would sit in the middle of the spectrum
  // whatever the music played.
  // And the register of this song: that height, remembered slowly, so that
  // the melody can be compared with the song's own usual height.
  float total = 0.0f;
  float weighted = 0.0f;
  float peak = 0.0f;
  for (std::size_t b = kMelodyLow; b <= kMelodyHigh; ++b) {
    const float level = bands_[b];
    peak = std::max(peak, level);
    const float weight = level * level;
    total += weight;
    weighted += weight * static_cast<float>(b);
  }
  // There has to be a melody to speak of: the leakage of the window into the
  // quiet bands is not one, and the register of the song must not be set
  // from it.
  if (peak > kMelodyFloor && total > 1e-6f) {
    const float height = weighted / total;
    height_ = height_follow(height_, height, dt);
    if (!home_set_) {
      home_ = height;
      home_set_ = true;
    } else {
      home_ = drift(home_, height_, dt, kHomeFall);
    }
  }
}

}  // namespace harker::app::game
