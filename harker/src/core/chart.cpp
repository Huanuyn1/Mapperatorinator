#include "core/chart.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <istream>
#include <stdexcept>
#include <string_view>
#include <system_error>

namespace harker {
namespace {

std::string_view trim(std::string_view s) {
  const std::size_t first = s.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos) return {};
  const std::size_t last = s.find_last_not_of(" \t\r\n");
  return s.substr(first, last - first + 1);
}

bool to_int(std::string_view s, long long& out) {
  s = trim(s);
  if (s.empty()) return false;
  const char* first = s.data();
  const char* last = s.data() + s.size();
  const auto result = std::from_chars(first, last, out);
  return result.ec == std::errc{} && result.ptr == last;
}

[[noreturn]] void fail(const std::string& what, std::size_t line_no) {
  throw std::runtime_error(what + " (line " + std::to_string(line_no) + ")");
}

void sort_notes(Chart& chart) {
  std::stable_sort(chart.notes.begin(), chart.notes.end(), [](const Note& a, const Note& b) {
    return a.time != b.time ? a.time < b.time : a.lane < b.lane;
  });
}

}  // namespace

SongTime Chart::last_time() const {
  SongTime last = 0;
  for (const Note& note : notes) last = std::max(last, note.end_time);
  return last;
}

std::size_t Chart::hold_count() const {
  return static_cast<std::size_t>(
      std::count_if(notes.begin(), notes.end(), [](const Note& note) { return note.is_hold(); }));
}

Chart parse_osu(std::istream& in) {
  Chart chart;
  std::string section;
  std::string raw;
  std::size_t line_no = 0;

  while (std::getline(in, raw)) {
    ++line_no;
    std::string_view line = trim(raw);
    if (line_no == 1 && line.starts_with("\xEF\xBB\xBF")) line.remove_prefix(3);
    if (line.empty() || line.starts_with("//")) continue;

    if (line.starts_with('[') && line.ends_with(']')) {
      section = std::string(line.substr(1, line.size() - 2));
      continue;
    }

    if (section == "HitObjects") {
      // x,y,time,type,hitSound,extras
      std::vector<std::string_view> fields;
      std::string_view rest = line;
      while (true) {
        const std::size_t comma = rest.find(',');
        fields.push_back(rest.substr(0, comma));
        if (comma == std::string_view::npos) break;
        rest.remove_prefix(comma + 1);
      }
      if (fields.size() < 5) fail("hit object has too few fields", line_no);

      long long x = 0;
      long long time_ms = 0;
      long long type = 0;
      if (!to_int(fields[0], x) || !to_int(fields[2], time_ms) || !to_int(fields[3], type)) {
        fail("hit object has a non-numeric field", line_no);
      }

      Note note;
      // osu!mania spreads the columns across x in [0, 512).
      const long long lane = x * chart.lanes / 512;
      note.lane = static_cast<int>(std::clamp<long long>(lane, 0, chart.lanes - 1));
      note.time = static_cast<SongTime>(time_ms) * kMicrosPerMilli;
      note.end_time = note.time;

      if (type & 128) {  // hold: the first extra field is the end time
        if (fields.size() < 6) fail("hold note without an end time", line_no);
        long long end_ms = 0;
        if (!to_int(fields[5].substr(0, fields[5].find(':')), end_ms)) {
          fail("hold note has a non-numeric end time", line_no);
        }
        note.end_time = std::max<SongTime>(note.time, static_cast<SongTime>(end_ms) * kMicrosPerMilli);
      }
      chart.notes.push_back(note);
      continue;
    }

    if (section != "General" && section != "Metadata" && section != "Difficulty") continue;
    const std::size_t colon = line.find(':');
    if (colon == std::string_view::npos) continue;
    const std::string_view key = trim(line.substr(0, colon));
    const std::string_view value = trim(line.substr(colon + 1));

    if (section == "General" && key == "AudioFilename") {
      chart.audio_file = std::string(value);
    } else if (section == "General" && key == "Mode") {
      long long mode = 0;
      if (to_int(value, mode) && mode != 3) {
        fail("only osu!mania beatmaps (Mode: 3) are supported", line_no);
      }
    } else if (section == "Metadata" && key == "Title") {
      chart.title = std::string(value);
    } else if (section == "Difficulty" && key == "CircleSize") {
      long long keys = 0;
      if (to_int(value, keys) && keys >= 1 && keys <= 10) chart.lanes = static_cast<int>(keys);
    }
  }

  sort_notes(chart);
  return chart;
}

Chart load_osu(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw std::runtime_error("cannot open beatmap: " + path);
  try {
    return parse_osu(in);
  } catch (const std::runtime_error& e) {
    throw std::runtime_error(path + ": " + e.what());
  }
}

std::vector<int> default_column_selection(int source_columns) {
  std::vector<int> selection(static_cast<std::size_t>(kGameLanes), -1);
  if (source_columns <= 0) return selection;
  if (source_columns <= kGameLanes) {
    for (int lane = 0; lane < source_columns; ++lane) selection[static_cast<std::size_t>(lane)] = lane;
    return selection;
  }
  // Thin the chart out evenly: the first lane takes the first column and the
  // last lane the last one.
  for (int lane = 0; lane < kGameLanes; ++lane) {
    selection[static_cast<std::size_t>(lane)] =
        static_cast<int>(static_cast<long long>(lane) * source_columns / kGameLanes);
  }
  return selection;
}

Chart select_columns(const Chart& chart, const std::vector<int>& selection, std::size_t* dropped) {
  if (selection.size() != static_cast<std::size_t>(kGameLanes)) {
    throw std::runtime_error("select_columns: the selection needs four entries");
  }

  Chart out;
  out.title = chart.title;
  out.audio_file = chart.audio_file;
  out.lanes = kGameLanes;

  // Which source column lands on which lane.
  std::vector<int> lane_of(static_cast<std::size_t>(std::max(chart.lanes, 0)), -1);
  for (std::size_t lane = 0; lane < selection.size(); ++lane) {
    const int source = selection[lane];
    if (source < 0) continue;
    if (source >= chart.lanes) {
      throw std::runtime_error("select_columns: source column " + std::to_string(source) +
                               " is outside the chart");
    }
    if (lane_of[static_cast<std::size_t>(source)] >= 0) {
      throw std::runtime_error("select_columns: source column " + std::to_string(source) +
                               " is used twice");
    }
    lane_of[static_cast<std::size_t>(source)] = static_cast<int>(lane);
  }

  std::size_t lost = 0;
  out.notes.reserve(chart.notes.size());
  for (const Note& note : chart.notes) {
    if (note.lane < 0 || note.lane >= chart.lanes) {
      ++lost;
      continue;
    }
    const int lane = lane_of[static_cast<std::size_t>(note.lane)];
    if (lane < 0) {
      ++lost;
      continue;
    }
    out.notes.push_back(Note{note.time, note.end_time, lane});
  }
  sort_notes(out);
  if (dropped != nullptr) *dropped = lost;
  return out;
}

Chart make_demo_chart() {
  Chart chart;
  chart.title = "harker demo";
  chart.lanes = 4;

  const SongTime beat = millis(500);  // 120 BPM
  const SongTime start = millis(2000);
  auto at = [=](int bar, int beat_in_bar, int half = 0) {
    return start + (bar * 4 + beat_in_bar) * beat + half * (beat / 2);
  };
  auto tap = [&](int bar, int beat_in_bar, int lane, int half = 0) {
    const SongTime t = at(bar, beat_in_bar, half);
    chart.notes.push_back(Note{t, t, lane});
  };
  auto hold = [&](int bar, int from_beat, int to_beat, int lane) {
    chart.notes.push_back(Note{at(bar, from_beat), at(bar, to_beat), lane});
  };

  // Bars 0-1: quarter notes walking across the lanes.
  for (int b = 0; b < 4; ++b) {
    tap(0, b, b);
    tap(1, b, 3 - b);
  }
  // Bar 2: eighth notes.
  const int walk[] = {0, 1, 2, 3, 2, 1, 0, 1};
  for (int i = 0; i < 8; ++i) tap(2, i / 2, walk[i], i % 2);
  // Bar 3: chords.
  tap(3, 0, 0);
  tap(3, 0, 3);
  tap(3, 2, 1);
  tap(3, 2, 2);
  // Bars 4-5: hold one lane while tapping another.
  hold(4, 0, 2, 0);
  tap(4, 0, 2, 1);
  tap(4, 1, 2);
  tap(4, 1, 2, 1);
  hold(5, 0, 2, 3);
  tap(5, 0, 1, 1);
  tap(5, 1, 1);
  tap(5, 1, 1, 1);
  // Bar 6: stream.
  const int stream[] = {0, 2, 1, 3, 2, 0, 3, 1};
  for (int i = 0; i < 8; ++i) tap(6, i / 2, stream[i], i % 2);
  // Bar 7: a chord on every beat.
  const int chords[][2] = {{0, 1}, {2, 3}, {0, 3}, {1, 2}};
  for (int b = 0; b < 4; ++b) {
    tap(7, b, chords[b][0]);
    tap(7, b, chords[b][1]);
  }
  // Bar 8: long hold with taps on two other lanes.
  hold(8, 0, 3, 1);
  tap(8, 1, 3);
  tap(8, 2, 3);
  tap(8, 1, 0, 1);
  // Bar 9: quarter notes. Bar 10: rest. Bar 11: final chord.
  for (int b = 0; b < 4; ++b) tap(9, b, b);
  for (int lane = 0; lane < 4; ++lane) tap(11, 0, lane);

  sort_notes(chart);
  return chart;
}

}  // namespace harker
