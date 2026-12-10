#include "app/note_states.hpp"

namespace harker::app {

void compute_note_states(const Chart& chart, const std::vector<Judgement>& results,
                         SongTime song_now, NoteStates* out) {
  const std::size_t count = chart.notes.size();
  out->state.assign(count, NoteState::Pending);
  out->tail_on_the_way.assign(count, false);

  for (const Judgement& judgement : results) {
    if (judgement.note >= count) continue;
    const Note& note = chart.notes[judgement.note];
    if (judgement.grade == Grade::Miss) {
      out->state[judgement.note] = NoteState::Missed;
      // A hold that was let go early (or never pressed) keeps its tail on the
      // field, dead, until the tail's own time is over.
      out->tail_on_the_way[judgement.note] = note.is_hold() && note.end_time > song_now;
    } else if (judgement.tail || !note.is_hold()) {
      // A tap that was hit, or a hold whose tail has been judged.
      out->state[judgement.note] = NoteState::Hit;
      out->tail_on_the_way[judgement.note] = false;
    } else {
      // The head of a hold that was hit: the tail is still held.
      out->state[judgement.note] = NoteState::Holding;
      out->tail_on_the_way[judgement.note] = true;
    }
  }

  // A tail that is still held stays on the field however long the hold is.
  // One that was let go early stays only until its own time is over.
  for (std::size_t i = 0; i < count; ++i) {
    if (!out->tail_on_the_way[i]) continue;
    if (out->state[i] != NoteState::Holding && chart.notes[i].end_time <= song_now) {
      out->tail_on_the_way[i] = false;
    }
  }
}

}  // namespace harker::app
