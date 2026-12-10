#include "core/replay.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace harker {
namespace {

constexpr SongTime kTapHold = millis(20);

// Parses a whole field as a number.
//
// std::stoll stops at the first character it cannot use and does not say how
// much it read, so "12abc" would pass as 12. The whole field has to be a
// number, or the file is damaged.
long long parse_number(const std::string& text) {
  std::size_t used = 0;
  const long long value = std::stoll(text, &used);
  if (used != text.size()) throw std::runtime_error("not a number: " + text);
  return value;
}

}  // namespace

void Replay::save(const std::string& path) const {
  std::ofstream out(path);
  if (!out) throw std::runtime_error("cannot write replay: " + path);
  for (const InputRecord& r : events_) {
    out << r.time << ',' << r.lane << ',' << (r.down ? 1 : 0) << '\n';
  }
  out.flush();
  if (!out) throw std::runtime_error("failed writing replay: " + path);
}

Replay Replay::load(const std::string& path) {
  std::ifstream in(path);
  if (!in) throw std::runtime_error("cannot open replay: " + path);

  Replay replay;
  std::string line;
  std::size_t line_no = 0;
  while (std::getline(in, line)) {
    ++line_no;
    // A file written on Windows ends its lines with CR LF. The carriage
    // return is not part of the value: without removing it, every release
    // would read as a press.
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    const std::size_t c1 = line.find(',');
    const std::size_t c2 = c1 == std::string::npos ? c1 : line.find(',', c1 + 1);
    if (c2 == std::string::npos) {
      throw std::runtime_error(path + ": malformed replay line " + std::to_string(line_no));
    }
    try {
      InputRecord r;
      r.time = static_cast<SongTime>(parse_number(line.substr(0, c1)));
      r.lane = static_cast<int>(parse_number(line.substr(c1 + 1, c2 - c1 - 1)));
      const std::string down = line.substr(c2 + 1);
      if (down != "0" && down != "1") {
        throw std::runtime_error("not a direction: " + down);
      }
      r.down = down == "1";
      replay.record(r);
    } catch (const std::exception&) {
      throw std::runtime_error(path + ": malformed replay line " + std::to_string(line_no));
    }
  }
  return replay;
}

Replay Replay::autoplay(const Chart& chart) {
  Replay replay;
  for (std::size_t i = 0; i < chart.notes.size(); ++i) {
    const Note& note = chart.notes[i];
    replay.record(InputRecord{note.time, note.lane, true});

    SongTime release = note.end_time;
    if (!note.is_hold()) {
      // Let go of a tap shortly after pressing, but before the next note in the
      // same lane so that press is not swallowed.
      release = note.time + kTapHold;
      for (std::size_t j = i + 1; j < chart.notes.size(); ++j) {
        if (chart.notes[j].lane != note.lane) continue;
        if (chart.notes[j].time < release) release = (note.time + chart.notes[j].time) / 2;
        break;
      }
    }
    replay.record(InputRecord{release, note.lane, false});
  }
  std::stable_sort(replay.events_.begin(), replay.events_.end(),
                   [](const InputRecord& a, const InputRecord& b) { return a.time < b.time; });
  return replay;
}

std::vector<SongTime> make_frame_times(SongTime duration, int hz, SongTime stall_at, SongTime stall) {
  std::vector<SongTime> times;
  if (hz <= 0) return times;
  const SongTime period = kMicrosPerSecond / hz;
  if (period <= 0) return times;
  for (SongTime t = 0; t <= duration; t += period) {
    times.push_back(stall_at >= 0 && t >= stall_at ? t + stall : t);
  }
  return times;
}

ReplayResult run_replay(const Chart& chart, const Replay& replay,
                        const std::vector<SongTime>& frame_times, JudgeWindows windows) {
  Session session(chart, windows);
  std::vector<InputRecord> events = replay.events();
  std::stable_sort(events.begin(), events.end(),
                   [](const InputRecord& a, const InputRecord& b) { return a.time < b.time; });

  std::size_t next = 0;
  for (const SongTime frame : frame_times) {
    while (next < events.size() && events[next].time <= frame) session.push(events[next++]);
    session.advance(frame);
  }
  // Anything left after the last frame still gets judged.
  while (next < events.size()) session.push(events[next++]);
  if (!frame_times.empty()) session.advance(frame_times.back());

  return ReplayResult{session.judge().results(), session.judge().score()};
}

}  // namespace harker
