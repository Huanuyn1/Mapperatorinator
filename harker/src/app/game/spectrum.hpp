// What the music is doing right now, for the picture behind the road.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "core/time.hpp"

namespace harker::app::game {

// How much there is in the bass, the mids and the treble, how loud it is, and
// a short piece of the waveform.
//
// It is worked out from the decoded music at the song's current position, so
// it needs neither the audio thread nor a microphone, and the same samples
// give the same numbers on every machine. Nothing here touches the judge.
// The envelopes (fast up, slow down) are the only thing kept between frames.
class Spectrum {
 public:
  // How many samples of the waveform are kept.
  static constexpr std::size_t kWave = 256;
  // The window the spectrum is taken from. 2048 samples at 48 kHz is 43 ms:
  // long enough to tell the bass from the mids, short enough that a hit is
  // seen as it is heard.
  static constexpr std::size_t kWindow = 2048;

  Spectrum();

  // Reads the `frames` of mono music at `sample_rate` around `song_now` and
  // moves the envelopes `dt` seconds on. A track that is missing, or a song
  // that has not started, leaves the envelopes falling and the wave silent.
  void update(const float* samples, std::size_t frames, int sample_rate, SongTime song_now, float dt);

  // Forgets everything: the next update starts from silence.
  void reset();

  // 0 to 1, each: the level of the band after the envelope.
  float bass() const { return bass_; }
  float mid() const { return mid_; }
  float treble() const { return treble_; }
  float rms() const { return rms_; }
  // The waveform: `kWave` samples that end at the current position, about
  // -1 to 1, taken every other sample.
  const std::array<float, kWave>& wave() const { return wave_; }

 private:
  // The fast Fourier transform of the window, in place.
  void transform(float* re, float* im) const;

  std::array<float, kWindow> window_{};          // the Hann window
  std::array<float, kWindow> cos_{};             // the twiddles, stage after stage
  std::array<float, kWindow> sin_{};
  std::array<std::uint16_t, kWindow> reverse_{};  // bit-reversed positions
  std::array<float, kWindow> re_{};
  std::array<float, kWindow> im_{};
  std::array<float, kWave> wave_{};
  float bass_ = 0.0f;
  float mid_ = 0.0f;
  float treble_ = 0.0f;
  float rms_ = 0.0f;
};

}  // namespace harker::app::game
