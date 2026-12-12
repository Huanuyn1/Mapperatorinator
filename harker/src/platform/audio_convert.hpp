// Turning an audio file into one the game can play.
#pragma once

#include <string>

namespace harker::platform {

// Converts an audio file (mp3, ogg, anything ffmpeg knows) into a WAV the
// game can play: 16-bit, one channel, at `sample_rate`.
//
// This shells out to a program on the machine, the way the chart generator
// does: SDL has no decoders but those formats. Returns false and says why
// when the program is not there or the conversion failed.
bool convert_audio_to_wav(const std::string& source, const std::string& target, int sample_rate,
                          std::string* error);

}  // namespace harker::platform
