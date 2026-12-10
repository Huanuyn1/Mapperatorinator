#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "app/config.hpp"
#include "core/chart.hpp"
#include "generator/generator.hpp"

// Where a run's chart and music come from, and the checks a generated chart
// has to pass. This is the one place the game meets the chart generator
// (src/generator); everything above it only sees a chart and an audio file.
//
// No SDL here: the same code serves the game, the --generate-only mode and the
// chart_gen tool. The contract is described in docs/generator-api.md.

namespace harker::app {

// What a run plays: the chart, already mapped onto the game's four lanes, and
// the audio that goes with it.
struct ChartSource {
  enum class Origin { File, Generator, Demo };

  Chart chart;
  // The audio to play, as an absolute path. Empty when there is none.
  std::string audio_path;
  Origin origin = Origin::Demo;
  // How the chart looked before it was mapped onto the four lanes.
  int source_columns = kGameLanes;
  // Which source column became each lane; -1 for a lane that stays empty.
  std::vector<int> selection;
  // Notes the mapping dropped, because their column was not selected.
  std::size_t dropped = 0;
};

// Picks the chart for a run: the file at `chart_path` when one is given, else
// one generated for `audio_path`, else the built-in demo. The audio is the
// command line's `audio_path` when one is given, else the file the chart names
// next to itself.
//
// A generated chart is checked before it is accepted: see check_generated().
// Returns false and says why in `error` when there is no chart to play.
bool load_chart_source(const Config& config, const std::string& chart_path,
                       const std::string& audio_path, ChartSource* out, std::string* error);

// Asks the configured generator for a chart of `audio_path` on the calling
// thread, which must not be the one that draws. `watch` says how far it has
// got and lets it be cancelled. Returns false and says why in `error` when
// there is no chart: the backend could not be made, it failed, or it was
// cancelled. `result` is what the backend returned either way.
bool generate_chart(const Config& config, const std::string& audio_path,
                    const generator::Watch& watch, generator::Result* result, std::string* error);

// Maps a chart that was read from somewhere other than a file onto the
// game's four lanes, the way load_chart_source does for its own.
void map_chart_source(const Config& config, const Chart& chart, ChartSource* out);

// Generates a chart for `audio_path`, checks it and writes its text to
// `output_path`. Nothing else is touched, and no window is needed.
bool generate_chart_file(const Config& config, const std::string& audio_path,
                         const std::string& output_path, std::string* error);

// Checks a chart a generator returned. `audio_file_name` is the name the
// beatmap's AudioFilename must have. `audio_duration` is how long the audio
// is, in microseconds; 0 means it was not measured and that check is skipped.
// Returns false and says why when the chart must not be played.
bool check_generated(const Chart& chart, const std::string& audio_file_name,
                     SongTime audio_duration, std::string* error);

// The part of the check that needs the length of the audio: no note may end
// after the music does. `audio_duration` of 0 means it was not measured.
bool check_audio_span(const Chart& chart, SongTime audio_duration, std::string* error);

// How long a WAV file is, in microseconds, read from its header. 0 when the
// file is not a WAV this can read.
SongTime wav_duration(const std::string& path);

// One line about a chart: its title, its notes, its holds and its columns.
void print_chart_summary(const Chart& chart);

}  // namespace harker::app
