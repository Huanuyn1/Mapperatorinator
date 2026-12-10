#pragma once

#include <cstdint>
#include <vector>

#include "core/chart.hpp"
#include "core/time.hpp"

namespace harker {

enum class Grade : std::uint8_t { Perfect, Great, Good, Miss };

struct JudgeWindows {
  SongTime perfect = millis(25);
  SongTime great = millis(50);
  SongTime good = millis(100);
  // An input is judged by its own timestamp, which may be older than the frame
  // that delivers it. A note is only given up as a miss once this grace has
  // passed on top of the good window, so late arrivals still count.
  SongTime input_grace = millis(100);
};

struct Judgement {
  std::uint32_t note = 0;  // index into Chart::notes
  Grade grade = Grade::Miss;
  SongTime delta = 0;      // input time minus note time; 0 for misses
  bool tail = false;       // true for the release of a hold
};

struct Score {
  int perfect = 0;
  int great = 0;
  int good = 0;
  int miss = 0;
  int combo = 0;
  int max_combo = 0;
  int points = 0;           // 0 .. 1'000'000
  int judged = 0;           // judgements made so far
  int total = 0;            // judgements the chart will produce
  int hits = 0;             // heads that were hit, for the offset average
  SongTime mean_delta = 0;  // average hit offset in microseconds, negative = early
};

const char* grade_name(Grade grade);

// Judges a chart from inputs. `chart` must outlive the judge.
//
// Every input carries the song time it happened at, and misses settle only when
// update() is told that time has passed them, so the outcome depends on the
// input timestamps and not on how often update() is called.
class Judge {
 public:
  Judge(const Chart& chart, JudgeWindows windows = {});

  // `at` is the song time of the event, not the time it was received.
  void input(int lane, bool down, SongTime at);
  void update(SongTime now);
  // Treats every held key as released, e.g. when the window loses focus.
  void release_all(SongTime at);

  bool finished() const { return remaining_ == 0; }
  const std::vector<Judgement>& results() const { return results_; }
  const Score& score() const { return score_; }
  const JudgeWindows& windows() const { return windows_; }

 private:
  static constexpr std::uint32_t kNone = 0xFFFFFFFFu;

  void settle(std::uint32_t note, Grade grade, SongTime delta, bool tail);
  void release_hold(int lane, SongTime at);

  const Chart& chart_;
  JudgeWindows windows_;
  std::vector<std::vector<std::uint32_t>> lane_notes_;  // note indices per lane, in time order
  std::vector<std::size_t> cursor_;                     // first note per lane not yet judged
  std::vector<bool> pressed_;
  std::vector<std::uint32_t> held_;  // hold each lane is holding, or kNone
  std::vector<Judgement> results_;
  Score score_;
  SongTime delta_sum_ = 0;
  long long weight_ = 0;
  int remaining_ = 0;
};

}  // namespace harker
