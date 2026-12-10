#pragma once

#include <string>
#include <vector>

#include "core/chart.hpp"

namespace harker::app {

// A short high tick: the hit sound.
std::vector<float> make_click(int sample_rate);

// Two rising notes: the camera goes into the screen.
std::vector<float> make_chime(int sample_rate);
// One short tick: a second of the countdown.
std::vector<float> make_tick(int sample_rate);

// A soft tick on every note head, for charts whose audio file is missing.
std::vector<float> make_note_ticks(const Chart& chart, int sample_rate);

// A kick drum on every beat from the start of the song to `duration`.
std::vector<float> make_metronome(SongTime duration, SongTime beat, int sample_rate);

// Decoding an audio file is not this layer's job: see
// platform::decode_audio_file. Finding the file a chart names is not either:
// see chart_source.hpp.

}  // namespace harker::app
