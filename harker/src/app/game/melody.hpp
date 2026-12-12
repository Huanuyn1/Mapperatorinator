// What the music is doing, turned into how the keys sound.
#pragma once

#include "app/game/spectrum.hpp"
#include "app/key_sound.hpp"

namespace harker::app::game {

// The picture behind the road already works out what the music is doing: how
// much of it is in the bass, the mids and the treble, how loud it is, and the
// level of each of 32 narrow bands. Those bands run from 40 Hz to 12 kHz, a
// third of an octave apart, so where the energy sits says how high the song
// is. The spectrum also remembers the register of the song: the height the
// melody usually sits at.
//
// The keys follow that:
//  * Their pitch is the melody's own motion: how far the melody is from
//    this song's usual register, moved onto a pentatonic scale, so that the
//    key always lands on a note that belongs and a rising line lifts the
//    key with it.
//  * Their volume follows the loudness of the song: a quiet passage gets a
//    quieter key, a loud one a louder key.
//
// The pitch is held until the music has really moved: the melody wobbles a
// little from one moment to the next, and a key that wobbled with it would
// sound out of tune with itself.
//
// This is a rule of the sound, not of the picture: the same numbers come
// from the same samples on every machine, and nothing here touches the
// judge.
class Melody {
 public:
  // Reads the spectrum and works out how the key should sound. Once a
  // frame, before the keys are pressed.
  void update(const Spectrum& spectrum);

  // How the key sounds at this moment.
  const KeySound::Tone& tone() const { return tone_; }

 private:
  KeySound::Tone tone_;
  float cents_ = 0.0f;  // the pitch the key is at now
  bool pitched_ = false;
};

}  // namespace harker::app::game
