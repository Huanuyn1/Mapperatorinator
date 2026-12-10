#pragma once

#include <cstdint>
#include <vector>

#include "core/chart.hpp"
#include "core/judge.hpp"
#include "core/time.hpp"

namespace harker {

// One input, stamped with the song time it happened at.
struct InputRecord {
  SongTime time = 0;
  std::int32_t lane = 0;
  bool down = true;
};

// Drives a Judge from a stream of inputs. The live game and the offline replay
// both go through this class, so a replay reproduces exactly what the live game
// would have judged for the same frame times.
class Session {
 public:
  Session(const Chart& chart, JudgeWindows windows = {}) : judge_(chart, windows) {}

  // Queues an input. It is applied by the next advance() at or after its time.
  void push(const InputRecord& record) { pending_.push_back(record); }

  // Applies queued inputs with time <= now in timestamp order, then settles
  // whatever has been missed up to now.
  void advance(SongTime now);

  const Judge& judge() const { return judge_; }

 private:
  Judge judge_;
  std::vector<InputRecord> pending_;
};

}  // namespace harker
