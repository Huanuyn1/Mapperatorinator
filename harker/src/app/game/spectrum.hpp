// What the music is doing right now, for the picture behind the road.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "core/time.hpp"

namespace harker::app::game {

// How much there is in the bass, the mids and the treble, how loud it is, and
// the level of each of 32 narrow bands.
//
// It is worked out from the decoded music at the song's current position, so
// it needs neither the audio thread nor a microphone, and the same samples
// give the same numbers on every machine. Nothing here touches the judge.
// The envelopes (fast up, slow down) are the only thing kept between frames.
class Spectrum {
 public:
  // How many narrow bands the spectrum is split into, from the bass up.
  static constexpr std::size_t kBands = 32;
  // The window the spectrum is taken from. 2048 samples at 48 kHz is 43 ms:
  // long enough to tell the bass from the mids, short enough that a hit is
  // seen as it is heard. A shorter window was tried and the melody could not
  // be read out of it: at 200 Hz there are only a few bins to a band.
  static constexpr std::size_t kWindow = 2048;
  // The bands that hold the melody: from about 200 Hz to about 4 kHz.
  static constexpr std::size_t kMelodyLow = 9;
  static constexpr std::size_t kMelodyHigh = 26;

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
  // The level of each of the `kBands` narrow bands, 0 to 1, from the bass
  // (index 0) to the treble: what the visualizer draws its rays with.
  const std::array<float, kBands>& bands() const { return bands_; }

  // Where the melody sits: the middle of the energy between about 200 Hz
  // and 4 kHz, as a number of bands. And the register of this song: that
  // height, remembered slowly, so that the melody can be compared with the
  // song's own usual height rather than with a fixed number.
  float melody_height() const { return height_; }
  float melody_home() const { return home_; }

 private:
  // The fast Fourier transform of the window, in place.
  void transform(float* re, float* im) const;

  std::array<float, kWindow> window_{};          // the Hann window
  std::array<float, kWindow> cos_{};             // the twiddles, stage after stage
  std::array<float, kWindow> sin_{};
  std::array<std::uint16_t, kWindow> reverse_{};  // bit-reversed positions
  std::array<float, kWindow> re_{};
  std::array<float, kWindow> im_{};
  std::array<float, kBands> bands_{};
  float bass_ = 0.0f;
  float mid_ = 0.0f;
  float treble_ = 0.0f;
  float rms_ = 0.0f;
  float height_ = 0.0f;  // where the melody sits now
  float home_ = 0.0f;    // where this song usually sits
  bool home_set_ = false;
};

}  // namespace harker::app::game
