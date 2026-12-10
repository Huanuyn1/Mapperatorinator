#pragma once

#include <cstddef>
#include <iosfwd>
#include <string>
#include <vector>

#include "core/time.hpp"

// The game always plays four columns. A chart with a different column count
// is mapped onto them before the judge sees it, so the judge, the picture and
// the input code only ever deal with four lanes.
inline constexpr int kGameLanes = 4;

namespace harker {

struct Note {
  SongTime time = 0;      // head, microseconds on the song timeline
  SongTime end_time = 0;  // equals `time` for taps, later for holds
  int lane = 0;

  bool is_hold() const { return end_time > time; }
};

struct Chart {
  std::string title;
  std::string audio_file;  // as named in the beatmap, may be empty
  int lanes = 4;
  std::vector<Note> notes;  // sorted by (time, lane)

  SongTime last_time() const;
  std::size_t hold_count() const;
};

// Parses an osu!mania beatmap. Throws std::runtime_error with a line number on
// malformed input or on a beatmap that is not osu!mania.
Chart parse_osu(std::istream& in);

// Reads and parses a beatmap file. Throws std::runtime_error.
Chart load_osu(const std::string& path);

// A small built-in four-key chart with taps, chords and holds over other lanes.
Chart make_demo_chart();

// Picks the source columns to use for a chart with `source_columns` columns.
//
// The result has kGameLanes entries; each one is the source column that
// becomes that lane, or -1 when the lane stays empty. A chart that already
// has four columns maps onto itself, a wider one is thinned out evenly and a
// narrower one fills the leftmost lanes.
std::vector<int> default_column_selection(int source_columns);

// Rewrites a chart so that every note sits on one of the game's four lanes.
//
// `selection[i]` is the source column that becomes lane i. Notes on columns
// that are not selected are dropped and counted through `dropped`. Throws
// std::runtime_error when the selection does not name four distinct columns
// of the chart.
Chart select_columns(const Chart& chart, const std::vector<int>& selection,
                     std::size_t* dropped);

}  // namespace harker
