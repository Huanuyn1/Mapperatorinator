#pragma once

#include <cstdint>
#include <vector>

#include "core/chart.hpp"
#include "core/judge.hpp"
#include "core/time.hpp"

namespace harker::app {

// What the picture needs to know about one note of the chart.
//
// These are worked out again from the judgements every frame. Nothing about
// them is kept between frames, so a mistake in the bookkeeping cannot survive
// one: the whole list is a function of the chart, the judgements and the song
// time, and nothing else.
enum class NoteState : std::uint8_t {
  Pending = 0,  // not judged yet
  Hit = 1,      // a tap that was hit, or a hold that is over
  Missed = 2,   // not hit
  Holding = 3,  // the head of a hold was hit and its tail is still held
};

struct NoteStates {
  // One entry per note of the chart, in the order of Chart::notes.
  std::vector<NoteState> state;
  // For a hold: whether its tail is still on its way. A hold that was let go
  // early keeps its tail on the field until the tail's own time has passed.
  std::vector<bool> tail_on_the_way;
};

// Works out the state of every note of `chart` from the judgements made so
// far and the current song time.
//
// The list of judgements is read from the beginning every time, so the result
// depends only on these three things and not on how often this is called.
// `out` is filled in and keeps its capacity, so a caller that calls this
// every frame does not allocate.
void compute_note_states(const Chart& chart, const std::vector<Judgement>& results,
                         SongTime song_now, NoteStates* out);

}  // namespace harker::app
