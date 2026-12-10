#include "core/judge.hpp"

#include <algorithm>

namespace harker {
namespace {

Grade grade_for(SongTime delta, const JudgeWindows& w) {
  const SongTime error = delta < 0 ? -delta : delta;
  if (error <= w.perfect) return Grade::Perfect;
  if (error <= w.great) return Grade::Great;
  return Grade::Good;
}

int weight_for(Grade grade) {
  switch (grade) {
    case Grade::Perfect: return 100;
    case Grade::Great: return 70;
    case Grade::Good: return 40;
    case Grade::Miss: break;
  }
  return 0;
}

}  // namespace

const char* grade_name(Grade grade) {
  switch (grade) {
    case Grade::Perfect: return "PERFECT";
    case Grade::Great: return "GREAT";
    case Grade::Good: return "GOOD";
    case Grade::Miss: return "MISS";
  }
  return "?";
}

Judge::Judge(const Chart& chart, JudgeWindows windows) : chart_(chart), windows_(windows) {
  lane_notes_.resize(static_cast<std::size_t>(std::max(chart.lanes, 0)));
  cursor_.assign(lane_notes_.size(), 0);
  pressed_.assign(lane_notes_.size(), false);
  held_.assign(lane_notes_.size(), kNone);

  for (std::size_t i = 0; i < chart.notes.size(); ++i) {
    const int lane = chart.notes[i].lane;
    if (lane < 0 || lane >= chart.lanes) continue;
    lane_notes_[static_cast<std::size_t>(lane)].push_back(static_cast<std::uint32_t>(i));
  }

  score_.total = static_cast<int>(chart.notes.size() + chart.hold_count());
  remaining_ = score_.total;
}

void Judge::settle(std::uint32_t note, Grade grade, SongTime delta, bool tail) {
  results_.push_back(Judgement{note, grade, delta, tail});
  if (grade == Grade::Miss) {
    ++score_.miss;
    score_.combo = 0;
  } else {
    switch (grade) {
      case Grade::Perfect: ++score_.perfect; break;
      case Grade::Great: ++score_.great; break;
      case Grade::Good: ++score_.good; break;
      case Grade::Miss: break;
    }
    ++score_.combo;
    score_.max_combo = std::max(score_.max_combo, score_.combo);
    if (!tail) {
      ++score_.hits;
      delta_sum_ += delta;
      score_.mean_delta = delta_sum_ / score_.hits;
    }
    weight_ += weight_for(grade);
  }
  ++score_.judged;
  --remaining_;
  if (score_.total > 0) {
    score_.points = static_cast<int>(weight_ * 1'000'000 / (static_cast<long long>(score_.total) * 100));
  }
}

void Judge::release_hold(int lane, SongTime at) {
  const std::uint32_t note = held_[static_cast<std::size_t>(lane)];
  if (note == kNone) return;
  held_[static_cast<std::size_t>(lane)] = kNone;
  const Note& n = chart_.notes[note];
  // Releasing within the good window of the end counts; holding through the end
  // is completed by update().
  settle(note, at >= n.end_time - windows_.good ? Grade::Perfect : Grade::Miss, 0, true);
}

void Judge::input(int lane, bool down, SongTime at) {
  if (lane < 0 || lane >= chart_.lanes) return;
  const std::size_t l = static_cast<std::size_t>(lane);

  if (!down) {
    if (!pressed_[l]) return;
    pressed_[l] = false;
    release_hold(lane, at);
    return;
  }

  if (pressed_[l]) return;  // key repeat
  pressed_[l] = true;

  const std::vector<std::uint32_t>& list = lane_notes_[l];
  if (cursor_[l] >= list.size()) return;
  const std::uint32_t note = list[cursor_[l]];
  const SongTime delta = at - chart_.notes[note].time;
  // Outside the window the note stays pending: too early to consume, and a late
  // one is given up by update().
  if (delta < -windows_.good || delta > windows_.good) return;

  ++cursor_[l];
  settle(note, grade_for(delta, windows_), delta, false);
  if (chart_.notes[note].is_hold()) held_[l] = note;
}

void Judge::update(SongTime now) {
  for (int lane = 0; lane < chart_.lanes; ++lane) {
    const std::size_t l = static_cast<std::size_t>(lane);
    const std::vector<std::uint32_t>& list = lane_notes_[l];
    while (cursor_[l] < list.size()) {
      const std::uint32_t note = list[cursor_[l]];
      const Note& n = chart_.notes[note];
      if (now - n.time <= windows_.good + windows_.input_grace) break;
      ++cursor_[l];
      settle(note, Grade::Miss, 0, false);
      if (n.is_hold()) settle(note, Grade::Miss, 0, true);
    }
    if (held_[l] != kNone && now >= chart_.notes[held_[l]].end_time) release_hold(lane, now);
  }
}

void Judge::release_all(SongTime at) {
  for (int lane = 0; lane < chart_.lanes; ++lane) input(lane, false, at);
}

}  // namespace harker
