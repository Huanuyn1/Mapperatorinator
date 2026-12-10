#pragma once

#include <string>
#include <vector>

#include "core/chart.hpp"
#include "core/judge.hpp"
#include "core/session.hpp"
#include "core/time.hpp"

namespace harker {

// A recorded input stream: the song time, lane and direction of every key event.
class Replay {
 public:
  void record(const InputRecord& record) { events_.push_back(record); }
  const std::vector<InputRecord>& events() const { return events_; }
  bool empty() const { return events_.empty(); }

  // Text format, one event per line: "time_us,lane,down" with down as 0 or 1.
  void save(const std::string& path) const;       // throws std::runtime_error
  static Replay load(const std::string& path);    // throws std::runtime_error

  // The inputs of a bot that presses exactly on each note and releases each hold
  // at its end.
  static Replay autoplay(const Chart& chart);

 private:
  std::vector<InputRecord> events_;
};

struct ReplayResult {
  std::vector<Judgement> judgements;  // in the order they were settled
  Score score;
};

// The times at which the game loop would call advance(), at `hz` frames per
// second. A stall of `stall` microseconds starting at `stall_at` delays every
// frame from there on; pass stall_at < 0 for none.
std::vector<SongTime> make_frame_times(SongTime duration, int hz, SongTime stall_at = -1,
                                       SongTime stall = 0);

// Feeds `replay` to a fresh Session at the given frame times. Frame times must
// be non-decreasing.
ReplayResult run_replay(const Chart& chart, const Replay& replay,
                        const std::vector<SongTime>& frame_times, JudgeWindows windows = {});

}  // namespace harker
