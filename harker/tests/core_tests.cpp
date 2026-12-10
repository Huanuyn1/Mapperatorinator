// Tests for src/core. No SDL, no OS headers: this must build and run anywhere.
#include <cmath>
#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/chart.hpp"
#include "core/judge.hpp"
#include "core/mixer.hpp"
#include "core/replay.hpp"
#include "core/ring_buffer.hpp"
#include "core/session.hpp"
#include "core/song_clock.hpp"
#include "platform/playfield.hpp"
#include "platform/zip_reader.hpp"
#include "zip_fixture.hpp"
#include "zip_fixture_blocks.hpp"

using namespace harker;

namespace {

int g_checks = 0;
int g_failures = 0;

#define CHECK(cond)                                                        \
  do {                                                                     \
    ++g_checks;                                                            \
    if (!(cond)) {                                                         \
      ++g_failures;                                                        \
      std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
    }                                                                      \
  } while (0)

template <typename A, typename B>
void check_eq(const A& actual, const B& expected, const char* actual_expr, const char* file,
              int line) {
  ++g_checks;
  if (!(actual == expected)) {
    ++g_failures;
    std::ostringstream os;
    os << actual << " vs " << expected;
    std::printf("  FAIL %s:%d: %s == expected (%s)\n", file, line, actual_expr, os.str().c_str());
  }
}

#define CHECK_EQ(actual, expected) check_eq((actual), (expected), #actual, __FILE__, __LINE__)

const SongTime kSecond = kMicrosPerSecond;

Chart chart_of(std::initializer_list<Note> notes, int lanes = 4) {
  Chart chart;
  chart.lanes = lanes;
  chart.notes = notes;
  return chart;
}

// --- chart ---------------------------------------------------------------

void test_parse_osu() {
  std::istringstream in(
      "osu file format v14\n"
      "\n"
      "[General]\n"
      "AudioFilename: song.mp3\n"
      "Mode: 3\n"
      "\n"
      "[Metadata]\n"
      "Title: Test Song\n"
      "\n"
      "[Difficulty]\n"
      "CircleSize: 4\n"
      "\n"
      "[HitObjects]\n"
      "448,192,1000,1,0,0:0:0:0:\n"
      "64,192,1500,1,0,0:0:0:0:\n"
      "320,192,2000,128,0,2500:0:0:0:0:\n"
      "192,192,500,1,0,0:0:0:0:\n");
  const Chart c = parse_osu(in);
  CHECK_EQ(c.title, std::string("Test Song"));
  CHECK_EQ(c.audio_file, std::string("song.mp3"));
  CHECK_EQ(c.lanes, 4);
  CHECK_EQ(c.notes.size(), std::size_t{4});
  if (c.notes.size() != 4) return;
  // Sorted by time; x of 64/192/320/448 maps to lane 0/1/2/3.
  CHECK_EQ(c.notes[0].time, millis(500));
  CHECK_EQ(c.notes[0].lane, 1);
  CHECK(!c.notes[0].is_hold());
  CHECK_EQ(c.notes[1].time, millis(1000));
  CHECK_EQ(c.notes[1].lane, 3);
  CHECK_EQ(c.notes[2].time, millis(1500));
  CHECK_EQ(c.notes[2].lane, 0);
  CHECK(c.notes[3].is_hold());
  CHECK_EQ(c.notes[3].time, millis(2000));
  CHECK_EQ(c.notes[3].end_time, millis(2500));
  CHECK_EQ(c.notes[3].lane, 2);
  CHECK_EQ(c.last_time(), millis(2500));
  CHECK_EQ(c.hold_count(), std::size_t{1});
}

void test_parse_osu_rejects_other_modes() {
  std::istringstream in("[General]\nMode: 0\n[HitObjects]\n100,100,0,1,0\n");
  bool threw = false;
  try {
    parse_osu(in);
  } catch (const std::runtime_error&) {
    threw = true;
  }
  CHECK(threw);

  std::istringstream broken("[HitObjects]\n100,100,0,128,0\n");
  threw = false;
  try {
    parse_osu(broken);
  } catch (const std::runtime_error&) {
    threw = true;
  }
  CHECK(threw);
}

void test_demo_chart() {
  const Chart c = make_demo_chart();
  CHECK_EQ(c.lanes, 4);
  CHECK(c.notes.size() > 40);
  CHECK(c.hold_count() >= 3);
  bool sorted = true;
  bool chord = false;
  for (std::size_t i = 0; i < c.notes.size(); ++i) {
    const Note& n = c.notes[i];
    if (n.lane < 0 || n.lane >= c.lanes) sorted = false;
    if (i > 0 && n.time < c.notes[i - 1].time) sorted = false;
    if (i > 0 && n.time == c.notes[i - 1].time && n.lane != c.notes[i - 1].lane) chord = true;
  }
  CHECK(sorted);
  CHECK(chord);
  CHECK(c.notes.front().time >= millis(2000));
}

// --- columns -------------------------------------------------------------

void test_default_column_selection() {
  // A chart that already has four columns maps onto itself.
  const std::vector<int> four = default_column_selection(4);
  CHECK_EQ(four.size(), std::size_t{4});
  CHECK_EQ(four[0], 0);
  CHECK_EQ(four[1], 1);
  CHECK_EQ(four[2], 2);
  CHECK_EQ(four[3], 3);

  // A wider chart is thinned out evenly, the first and the last column stay.
  const std::vector<int> seven = default_column_selection(7);
  CHECK_EQ(seven.size(), std::size_t{4});
  CHECK_EQ(seven[0], 0);
  CHECK_EQ(seven[3], 5);
  for (std::size_t i = 1; i < seven.size(); ++i) CHECK(seven[i] > seven[i - 1]);

  // A narrower chart fills the leftmost lanes and leaves the rest empty.
  const std::vector<int> two = default_column_selection(2);
  CHECK_EQ(two[0], 0);
  CHECK_EQ(two[1], 1);
  CHECK_EQ(two[2], -1);
  CHECK_EQ(two[3], -1);
}

void test_select_columns() {
  // Two lanes of notes, the first and the third column of a four column chart.
  const Chart chart = chart_of({Note{kSecond, kSecond, 0}, Note{kSecond, kSecond, 2},
                                Note{kSecond, kSecond, 3}},
                               4);
  std::size_t dropped = 0;
  const Chart mapped = select_columns(chart, {0, -1, 2, 3}, &dropped);
  CHECK_EQ(mapped.lanes, 4);
  CHECK_EQ(mapped.notes.size(), std::size_t{3});
  CHECK_EQ(dropped, std::size_t{0});
  // Lane 0 stays lane 0, lane 2 becomes lane 2 (index two of the selection),
  // lane 3 becomes lane 3.
  CHECK_EQ(mapped.notes[0].lane, 0);
  CHECK_EQ(mapped.notes[1].lane, 2);
  CHECK_EQ(mapped.notes[2].lane, 3);

  // A lane that is not selected loses its notes.
  const Chart thin = select_columns(chart, {0, 1, 2, -1}, &dropped);
  CHECK_EQ(thin.notes.size(), std::size_t{2});
  CHECK_EQ(dropped, std::size_t{1});

  // The notes are sorted by time and lane again.
  const Chart jumbled = chart_of({Note{2 * kSecond, 2 * kSecond, 3},
                                  Note{kSecond, kSecond, 2},
                                  Note{kSecond, kSecond, 0}},
                                 4);
  const Chart sorted = select_columns(jumbled, {0, 1, 2, 3}, &dropped);
  CHECK_EQ(sorted.notes[0].time, kSecond);
  CHECK_EQ(sorted.notes[0].lane, 0);
  CHECK_EQ(sorted.notes[1].lane, 2);
  CHECK_EQ(sorted.notes[2].time, 2 * kSecond);

  // A source column outside the chart is refused.
  bool threw = false;
  try {
    select_columns(chart, {0, 1, 2, 9}, &dropped);
  } catch (const std::runtime_error&) {
    threw = true;
  }
  CHECK(threw);
}

void test_seven_column_chart_plays_on_four_lanes() {
  Chart chart;
  chart.lanes = 7;
  for (int lane = 0; lane < 7; ++lane) {
    chart.notes.push_back(Note{kSecond, kSecond, lane});
  }
  const std::vector<int> selection = default_column_selection(chart.lanes);
  std::size_t dropped = 0;
  const Chart mapped = select_columns(chart, selection, &dropped);
  CHECK_EQ(mapped.lanes, 4);
  CHECK_EQ(mapped.notes.size(), std::size_t{4});
  CHECK_EQ(dropped, std::size_t{3});
  for (const Note& note : mapped.notes) CHECK(note.lane >= 0 && note.lane < 4);
}

// --- playfield ------------------------------------------------------------

void test_playfield_lane_geometry() {
  // The lanes are centred in the logical width, so the picture and the input
  // code have to agree on where they are. The test uses the game's own
  // numbers: 176 wide, with 88 between the two hands.
  platform::Playfield field;
  field.width = 1280;
  field.lanes = 4;
  field.lane_width = 176.0f;
  field.lane_gap = 88.0f;
  CHECK_EQ(field.field_width(), 792.0f);
  CHECK_EQ(field.field_x(), 244.0f);
  CHECK_EQ(field.lane_x(0), 244.0f);
  CHECK_EQ(field.lane_x(1), 420.0f);
  CHECK_EQ(field.lane_x(2), 684.0f);
  CHECK_EQ(field.lane_x(3), 860.0f);

  // A lane is 176 wide: its middle belongs to it, and its right edge to the
  // lane on the right of it.
  CHECK_EQ(field.lane_at(243.0f), 0);
  CHECK_EQ(field.lane_at(244.0f), 0);
  CHECK_EQ(field.lane_at(419.0f), 0);
  CHECK_EQ(field.lane_at(420.0f), 1);
  CHECK_EQ(field.lane_at(595.0f), 1);

  // In the gap between the hands, the nearer hand takes the touch.
  CHECK_EQ(field.lane_at(596.0f), 1);
  CHECK_EQ(field.lane_at(639.0f), 1);
  CHECK_EQ(field.lane_at(640.0f), 2);
  CHECK_EQ(field.lane_at(683.0f), 2);

  CHECK_EQ(field.lane_at(684.0f), 2);
  CHECK_EQ(field.lane_at(859.0f), 2);
  CHECK_EQ(field.lane_at(860.0f), 3);
  CHECK_EQ(field.lane_at(1035.0f), 3);
  CHECK_EQ(field.lane_at(1036.0f), 3);

  // Outside the lane area the nearest lane takes the touch.
  CHECK_EQ(field.lane_at(0.0f), 0);
  CHECK_EQ(field.lane_at(1279.0f), 3);
}

void test_playfield_slide() {
  // A finger that slides from one lane to the next. It has to be `margin`
  // pixels past the edge before it counts as having moved, so that a finger
  // resting on an edge does not flip between the two lanes.
  platform::Playfield field;
  field.width = 1280;
  field.lanes = 4;
  field.lane_width = 176.0f;
  field.lane_gap = 88.0f;

  // From lane 0 to lane 1: past 420, the left edge of lane 1.
  CHECK_EQ(field.lane_at(429.0f, 0, 10.0f), 0);
  CHECK_EQ(field.lane_at(430.0f, 0, 10.0f), 1);
  // And back: past 420 the other way, which is 10 pixels inside lane 0.
  CHECK_EQ(field.lane_at(411.0f, 1, 10.0f), 1);
  CHECK_EQ(field.lane_at(410.0f, 1, 10.0f), 0);

  // Across the gap, from the left hand to the right hand: past 684.
  CHECK_EQ(field.lane_at(693.0f, 1, 10.0f), 1);
  CHECK_EQ(field.lane_at(694.0f, 1, 10.0f), 2);
  // A fast slide that skips a lane lands on the lane under the finger.
  CHECK_EQ(field.lane_at(700.0f, 0, 10.0f), 2);

  // Without a margin it is the plain mapping: the edge belongs to the lane
  // on the right.
  CHECK_EQ(field.lane_at(420.0f, 0), 1);
  CHECK_EQ(field.lane_at(419.0f, 1), 0);
}

// --- zip --------------------------------------------------------------------

void test_zip_reader() {
  using platform::ZipReader;
  ZipReader package;
  std::string error;
  CHECK(package.open(std::vector<std::uint8_t>(kTestPackage, kTestPackage + sizeof(kTestPackage)), &error));
  CHECK_EQ(package.entries().size(), std::size_t{2});
  if (package.entries().size() != 2) return;
  CHECK_EQ(package.entries()[0].name, std::string("song.osu"));
  CHECK_EQ(package.entries()[0].method, std::uint16_t{8});   // deflated
  CHECK_EQ(package.entries()[1].name, std::string("audio.wav"));
  CHECK_EQ(package.entries()[1].method, std::uint16_t{0});   // stored as it is

  std::vector<std::uint8_t> bytes;
  CHECK(package.read(package.entries()[0], &bytes, &error));
  CHECK_EQ(bytes.size(), package.entries()[0].size);
  // The first and the last line of the beatmap come out as they went in.
  const std::string text(bytes.begin(), bytes.end());
  CHECK(text.rfind("osu file format v14", 0) == 0);
  CHECK(text.find("64,192,24800,1,0,0:0:0:0:\n") != std::string::npos);
  CHECK(package.read(package.entries()[1], &bytes, &error));
  CHECK_EQ(bytes.size(), std::size_t{2044});
  CHECK_EQ(bytes[0], std::uint8_t{'R'});
  CHECK_EQ(bytes[2043], static_cast<std::uint8_t>((1999 * 7 + 1999 / 3) & 0xFF));  // the last sample

  // An archive with its last bytes cut off is refused, not read.
  ZipReader damaged;
  CHECK(!damaged.open(std::vector<std::uint8_t>(kTestPackage, kTestPackage + 20), &error));
}

void test_zip_reader_long_codes_and_blocks() {
  using platform::ZipReader;
  ZipReader package;
  std::string error;
  CHECK(package.open(std::vector<std::uint8_t>(kBlocksPackage, kBlocksPackage + sizeof(kBlocksPackage)), &error));
  CHECK_EQ(package.entries().size(), std::size_t{3});
  if (package.entries().size() != 3) return;
  // Each entry comes out the size it was made, with the bytes it was made
  // from: a code longer than the lookup table's reach, several blocks in one
  // stream with empty stored blocks between them, and a block with the fixed
  // codes. The first fixture has none of these.
  for (std::size_t i = 0; i < 3; ++i) {
    const platform::ZipEntry& entry = package.entries()[i];
    CHECK_EQ(entry.name, std::string(kBlocksEntries[i].name));
    std::vector<std::uint8_t> bytes;
    CHECK(package.read(entry, &bytes, &error));
    CHECK_EQ(bytes.size(), kBlocksEntries[i].size);
    CHECK_EQ(platform::zip_crc32(bytes.data(), bytes.size()), kBlocksEntries[i].crc);
  }
}

// --- judge ---------------------------------------------------------------

// One tap at t = 1 s on lane 0, pressed at 1 s + delta.
Grade grade_of_press(SongTime delta) {
  const Chart chart = chart_of({Note{kSecond, kSecond, 0}});
  Judge judge(chart);
  judge.input(0, true, kSecond + delta);
  judge.update(kSecond + delta + millis(1));
  return judge.results().empty() ? Grade::Miss : judge.results()[0].grade;
}

void test_judge_windows() {
  CHECK(grade_of_press(0) == Grade::Perfect);
  CHECK(grade_of_press(millis(25)) == Grade::Perfect);
  CHECK(grade_of_press(-millis(25)) == Grade::Perfect);
  CHECK(grade_of_press(millis(25) + 1) == Grade::Great);
  CHECK(grade_of_press(millis(50)) == Grade::Great);
  CHECK(grade_of_press(-millis(50)) == Grade::Great);
  CHECK(grade_of_press(millis(50) + 1) == Grade::Good);
  CHECK(grade_of_press(-millis(50) - 1) == Grade::Good);
  CHECK(grade_of_press(millis(100)) == Grade::Good);
  CHECK(grade_of_press(-millis(100)) == Grade::Good);
  CHECK(grade_of_press(millis(100) + 1) == Grade::Miss);
  // Too early: the press is ignored and the note is later given up.
  CHECK(grade_of_press(-millis(100) - 1) == Grade::Miss);
}

void test_judge_delta_and_score() {
  const Chart chart = chart_of({Note{kSecond, kSecond, 0}, Note{kSecond, kSecond, 1}});
  Judge judge(chart);
  judge.input(0, true, kSecond - millis(10));
  judge.input(1, true, kSecond + millis(30));
  CHECK_EQ(judge.results().size(), std::size_t{2});
  CHECK_EQ(judge.results()[0].delta, -millis(10));
  CHECK_EQ(judge.results()[1].delta, millis(30));
  CHECK_EQ(judge.score().perfect, 1);
  CHECK_EQ(judge.score().great, 1);
  CHECK_EQ(judge.score().combo, 2);
  CHECK_EQ(judge.score().max_combo, 2);
  CHECK_EQ(judge.score().points, 850000);
  CHECK_EQ(judge.score().mean_delta, millis(10));
  CHECK(judge.finished());

  judge.input(2, true, kSecond);  // lane without notes
  judge.input(-1, true, kSecond);
  judge.input(9, true, kSecond);
  CHECK_EQ(judge.results().size(), std::size_t{2});
}

void test_judge_early_press_does_not_consume() {
  const Chart chart = chart_of({Note{kSecond, kSecond, 0}});
  Judge judge(chart);
  judge.input(0, true, kSecond - millis(300));  // outside the window
  CHECK_EQ(judge.results().size(), std::size_t{0});
  judge.input(0, false, kSecond - millis(200));
  judge.input(0, true, kSecond - millis(5));
  CHECK_EQ(judge.results().size(), std::size_t{1});
  CHECK(judge.results()[0].grade == Grade::Perfect);

  // A second press without a release is a key repeat and is ignored.
  judge.input(0, true, kSecond);
  CHECK_EQ(judge.results().size(), std::size_t{1});
}

void test_judge_miss_grace() {
  const Chart chart = chart_of({Note{kSecond, kSecond, 0}});
  const JudgeWindows w;

  // The frame that delivers a late input is 150 ms behind the note; the input
  // itself is 90 ms late. Still inside the grace, so it counts.
  {
    Judge judge(chart);
    judge.update(kSecond + millis(150));
    judge.input(0, true, kSecond + millis(90));
    CHECK_EQ(judge.results().size(), std::size_t{1});
    CHECK(judge.results()[0].grade == Grade::Good);
  }
  // 250 ms behind: the note was already given up.
  {
    Judge judge(chart);
    judge.update(kSecond + millis(250));
    judge.input(0, true, kSecond + millis(90));
    CHECK_EQ(judge.results().size(), std::size_t{1});
    CHECK(judge.results()[0].grade == Grade::Miss);
  }
  // The grace boundary itself: good + grace is still open, one microsecond later is not.
  {
    Judge judge(chart);
    judge.update(kSecond + w.good + w.input_grace);
    CHECK_EQ(judge.results().size(), std::size_t{0});
    judge.update(kSecond + w.good + w.input_grace + 1);
    CHECK_EQ(judge.results().size(), std::size_t{1});
    CHECK(judge.results()[0].grade == Grade::Miss);
    CHECK(judge.finished());
  }
}

void test_judge_holds() {
  const Chart chart = chart_of({Note{kSecond, 2 * kSecond, 0}});
  const auto head = [](const Judge& j) { return j.results()[0]; };
  const auto tail = [](const Judge& j) { return j.results()[1]; };

  {  // released on the end
    Judge judge(chart);
    judge.input(0, true, kSecond);
    judge.input(0, false, 2 * kSecond);
    CHECK_EQ(judge.results().size(), std::size_t{2});
    CHECK(!head(judge).tail);
    CHECK(head(judge).grade == Grade::Perfect);
    CHECK(tail(judge).tail);
    CHECK(tail(judge).grade == Grade::Perfect);
    CHECK(judge.finished());
  }
  {  // released exactly at the edge of the good window
    Judge judge(chart);
    judge.input(0, true, kSecond);
    judge.input(0, false, 2 * kSecond - millis(100));
    CHECK(tail(judge).grade == Grade::Perfect);
  }
  {  // released too early
    Judge judge(chart);
    judge.input(0, true, kSecond);
    judge.input(0, false, 2 * kSecond - millis(101));
    CHECK(tail(judge).grade == Grade::Miss);
    CHECK_EQ(judge.score().max_combo, 1);
    CHECK(judge.finished());
  }
  {  // never released: holding through the end completes it
    Judge judge(chart);
    judge.input(0, true, kSecond);
    judge.update(3 * kSecond);
    CHECK_EQ(judge.results().size(), std::size_t{2});
    CHECK(tail(judge).grade == Grade::Perfect);
    CHECK(judge.finished());
  }
  {  // missed head: both judgements are misses
    Judge judge(chart);
    judge.update(2 * kSecond);
    CHECK_EQ(judge.results().size(), std::size_t{2});
    CHECK(head(judge).grade == Grade::Miss);
    CHECK(tail(judge).grade == Grade::Miss);
    CHECK(judge.finished());
  }
  {  // focus lost mid-hold
    Judge judge(chart);
    judge.input(0, true, kSecond);
    judge.release_all(millis(1500));
    CHECK(tail(judge).grade == Grade::Miss);
  }
}

void test_judge_chords() {
  const Chart chart = chart_of({Note{kSecond, kSecond, 0}, Note{kSecond, kSecond, 3}});
  Judge judge(chart);
  judge.input(3, true, kSecond + millis(3));
  judge.input(0, true, kSecond - millis(2));
  CHECK_EQ(judge.results().size(), std::size_t{2});
  CHECK_EQ(judge.score().perfect, 2);
  CHECK_EQ(judge.score().total, 2);
}

// --- session and replay --------------------------------------------------

void test_session_orders_inputs_by_time() {
  const Chart chart = chart_of({Note{kSecond, kSecond, 0}});
  Session session(chart);
  session.push(InputRecord{kSecond, 0, true});           // the hit
  session.push(InputRecord{kSecond - millis(500), 0, true});  // an early press, arrives late
  session.push(InputRecord{kSecond - millis(400), 0, false});
  session.advance(kSecond + millis(1));
  // In time order the early press and its release come first, so the real hit
  // lands on an unpressed key.
  CHECK_EQ(session.judge().results().size(), std::size_t{1});
  CHECK(session.judge().results()[0].grade == Grade::Perfect);
}

bool same_judgements(const std::vector<Judgement>& a, const std::vector<Judgement>& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (a[i].note != b[i].note || a[i].grade != b[i].grade || a[i].delta != b[i].delta ||
        a[i].tail != b[i].tail) {
      return false;
    }
  }
  return true;
}

void test_autoplay_is_frame_rate_independent() {
  const Chart chart = make_demo_chart();
  const Replay bot = Replay::autoplay(chart);
  const SongTime duration = chart.last_time() + kSecond;

  const ReplayResult base = run_replay(chart, bot, make_frame_times(duration, 60));
  CHECK_EQ(base.judgements.size(), chart.notes.size() + chart.hold_count());
  CHECK_EQ(base.score.miss, 0);
  CHECK_EQ(base.score.perfect, base.score.total);
  CHECK_EQ(base.score.points, 1000000);

  for (int hz : {30, 120, 144, 240}) {
    const ReplayResult r = run_replay(chart, bot, make_frame_times(duration, hz));
    CHECK(same_judgements(base.judgements, r.judgements));
  }
  // A frame that stalls for 50 ms at 60 Hz.
  const ReplayResult stalled =
      run_replay(chart, bot, make_frame_times(duration, 60, millis(5000), millis(50)));
  CHECK(same_judgements(base.judgements, stalled.judgements));
}

void test_imperfect_replay_is_frame_rate_independent() {
  const Chart chart = make_demo_chart();
  // Offset every press by a fixed pattern, including presses that land outside
  // the good window and must become misses.
  const SongTime offsets[] = {millis(-20), millis(30), millis(80), millis(-70),
                              millis(120), millis(-110), millis(5), millis(0)};
  Replay human;
  std::size_t i = 0;
  const Replay bot = Replay::autoplay(chart);
  for (const InputRecord& e : bot.events()) {
    if (!e.down) {
      human.record(e);
      continue;
    }
    InputRecord r = e;
    r.time = e.time + offsets[i++ % 8];
    human.record(r);
  }

  const SongTime duration = chart.last_time() + kSecond;
  const ReplayResult base = run_replay(chart, human, make_frame_times(duration, 60));
  CHECK(base.score.miss > 0);
  CHECK(base.score.perfect > 0);
  CHECK(base.score.good > 0);
  for (int hz : {30, 120, 144}) {
    const ReplayResult r = run_replay(chart, human, make_frame_times(duration, hz));
    CHECK(same_judgements(base.judgements, r.judgements));
  }
  const ReplayResult stalled =
      run_replay(chart, human, make_frame_times(duration, 60, millis(5000), millis(50)));
  CHECK(same_judgements(base.judgements, stalled.judgements));
}

void test_replay_save_load() {
  const Chart chart = make_demo_chart();
  const Replay bot = Replay::autoplay(chart);
  const std::string path = "harker_test_replay.tmp";
  bot.save(path);
  const Replay loaded = Replay::load(path);
  std::remove(path.c_str());
  CHECK_EQ(loaded.events().size(), bot.events().size());
  bool same = loaded.events().size() == bot.events().size();
  for (std::size_t i = 0; same && i < loaded.events().size(); ++i) {
    same = loaded.events()[i].time == bot.events()[i].time &&
           loaded.events()[i].lane == bot.events()[i].lane &&
           loaded.events()[i].down == bot.events()[i].down;
  }
  CHECK(same);

  bool threw = false;
  try {
    Replay::load("does-not-exist.csv");
  } catch (const std::runtime_error&) {
    threw = true;
  }
  CHECK(threw);
}

// A replay file written on Windows ends its lines with CR LF. The carriage
// return is not part of the value: without removing it, every release reads
// as a press and the whole run is judged wrong.
void test_replay_loads_crlf() {
  const std::string path = "harker_test_crlf_replay.tmp";
  {
    std::ofstream out(path, std::ios::binary);
    out << "1000,2,1\r\n" << "1500,2,0\r\n" << "2000,3,1\r\n";
  }
  const Replay loaded = Replay::load(path);
  std::remove(path.c_str());
  CHECK_EQ(loaded.events().size(), std::size_t{3});
  if (loaded.events().size() != 3) return;
  CHECK_EQ(loaded.events()[0].time, SongTime{1000});
  CHECK_EQ(loaded.events()[0].lane, 2);
  CHECK(loaded.events()[0].down);
  CHECK_EQ(loaded.events()[1].time, SongTime{1500});
  CHECK(!loaded.events()[1].down);
  CHECK_EQ(loaded.events()[2].time, SongTime{2000});
  CHECK(loaded.events()[2].down);
}

// A damaged replay file has to be refused, not guessed at. std::stoll stops at
// the first character it cannot use, so "12abc" would pass as 12.
void test_replay_rejects_damaged_lines() {
  const std::string path = "harker_test_bad_replay.tmp";
  const char* bad_lines[] = {
      "1000,2,1\n12abc,1,0\n",  // trailing rubbish in the time
      "1000,2,1\n1500,x,0\n",   // not a number in the lane
      "1000,2,1\n1500,1,2\n",   // not a direction
      "1000,2\n",               // a field is missing
  };
  for (const char* content : bad_lines) {
    {
      std::ofstream out(path, std::ios::binary);
      out << content;
    }
    bool threw = false;
    try {
      Replay::load(path);
    } catch (const std::runtime_error&) {
      threw = true;
    }
    CHECK(threw);
  }
  std::remove(path.c_str());
}

// --- song clock ----------------------------------------------------------

ClockSample sample_at(std::int64_t host_ns, std::int64_t rate = 48000, std::int64_t drift_us = 0) {
  ClockSample s;
  s.rate = rate;
  s.host_ns = host_ns;
  s.frames = (host_ns * rate) / kNanosPerSecond + drift_us * rate / kMicrosPerSecond;
  return s;
}

void test_song_clock_tracks_samples() {
  const std::int64_t t0 = 5 * kNanosPerSecond;
  const std::int64_t five_ms = 5 * kNanosPerMicro * kMicrosPerMilli;

  SongClock clock;
  CHECK(!clock.locked());
  CHECK_EQ(clock.at(123456789), SongTime{0});
  CHECK_EQ(clock.now(123456789), SongTime{0});

  clock.update(sample_at(t0));
  CHECK(clock.locked());
  CHECK_EQ(clock.rate(), std::int64_t{48000});
  CHECK_EQ(clock.at(t0), SongTime{5 * kSecond});
  CHECK_EQ(clock.at(t0 + five_ms), 5 * kSecond + millis(5));  // extrapolates forward
  CHECK_EQ(clock.at(t0 - five_ms), 5 * kSecond - millis(5));  // and back
  CHECK_EQ(clock.host_time_for(5 * kSecond + millis(5)), t0 + five_ms);

  // Different sample rate.
  SongClock clock44;
  clock44.update(sample_at(t0, 44100));
  CHECK_EQ(clock44.at(t0 + five_ms), 5 * kSecond + millis(5));

  // Calibration: the device is heard 20 ms after it is reported.
  SongClock late(millis(20));
  late.update(sample_at(t0));
  CHECK_EQ(late.at(t0), 5 * kSecond - millis(20));
}

void test_song_clock_is_monotonic_under_jitter() {
  SongClock clock;
  const std::int64_t t0 = 10 * kNanosPerSecond;
  clock.update(sample_at(t0));

  // Reports every 10 ms whose position wanders by up to +-2 ms, in a fixed pattern.
  const std::int64_t jitter_us[] = {2000, -1500, 1000, -2000, 500, -500, 1800, -1200};
  SongTime previous = clock.now(t0);
  SongTime worst = 0;
  for (int i = 1; i <= 200; ++i) {
    const std::int64_t host = t0 + i * 10 * kNanosPerMicro * kMicrosPerMilli;
    clock.update(sample_at(host, 48000, jitter_us[i % 8]));
    const SongTime ideal = 10 * kSecond + i * millis(10);
    const SongTime t = clock.now(host);
    CHECK(t >= previous);
    previous = t;
    const SongTime error = t > ideal ? t - ideal : ideal - t;
    if (error > worst) worst = error;
  }
  // The smoothed clock stays within the amplitude of the reports' own jitter.
  CHECK(worst <= millis(4));
  CHECK_EQ(clock.stats().snaps, 0u);
  CHECK_EQ(clock.stats().samples, 201u);
}

void test_song_clock_snaps_and_freezes() {
  SongClock clock;
  const std::int64_t t0 = 10 * kNanosPerSecond;
  clock.update(sample_at(t0));
  CHECK_EQ(clock.now(t0 + 50 * kNanosPerMicro * kMicrosPerMilli), 10 * kSecond + millis(50));

  // A report 200 ms ahead (an underrun, a seek) replaces the line.
  ClockSample jump = sample_at(t0 + kNanosPerSecond);
  jump.frames += 200 * 48;
  clock.update(jump);
  CHECK_EQ(clock.stats().snaps, 1u);
  CHECK_EQ(clock.now(t0 + kNanosPerSecond), 11 * kSecond + millis(200));

  // No more reports: song time may not run more than 100 ms past the last one.
  CHECK_EQ(clock.now(t0 + 10 * kNanosPerSecond), 11 * kSecond + millis(300));

  // A report behind the clock's own extrapolation is followed too.
  ClockSample back = sample_at(t0 + 2 * kNanosPerSecond);
  clock.update(back);
  CHECK_EQ(clock.stats().snaps, 2u);
  CHECK_EQ(clock.now(t0 + 2 * kNanosPerSecond), 12 * kSecond);
  CHECK_EQ(clock.now(t0 + 2 * kNanosPerSecond + 50 * kNanosPerMicro * kMicrosPerMilli),
           12 * kSecond + millis(50));

  // Invalid reports are ignored.
  const std::uint32_t before = clock.stats().samples;
  clock.update(ClockSample{});
  CHECK_EQ(clock.stats().samples, before);
}

// --- mixer and ring buffer ----------------------------------------------

void test_mixer() {
  std::vector<float> music(100, 0.5f);
  std::vector<float> click(4, 0.25f);
  Mixer mixer(48000, 2);
  mixer.set_music(music.data(), music.size());
  const int id = mixer.add_sample(click.data(), click.size());
  CHECK_EQ(id, 0);
  mixer.set_master_gain(1.0f);

  std::vector<float> out(2 * 10, -1.0f);
  mixer.render(out.data(), 10);
  for (float v : out) CHECK(v == 0.5f);
  CHECK_EQ(mixer.stats().frames_rendered, std::int64_t{10});

  mixer.trigger(id, 1.0f);
  mixer.render(out.data(), 10);
  // frames 10..13 carry the click on top of the music, the rest is music alone
  CHECK(out[0] == 0.75f);
  CHECK(out[6] == 0.75f);
  CHECK(out[8] == 0.5f);
  CHECK_EQ(mixer.stats().active_voices, 0u);  // the click is over

  for (int i = 0; i < 6; ++i) mixer.render(out.data(), 10);  // frames 20..79 of the music
  CHECK(out[0] == 0.5f);
  mixer.render(out.data(), 10);  // frames 80..89
  CHECK(out[0] == 0.5f);
  mixer.render(out.data(), 10);  // frames 90..99: the last of the music
  CHECK(out[0] == 0.5f);
  mixer.render(out.data(), 10);  // the music has ended
  CHECK(out[0] == 0.0f);
  CHECK(out[19] == 0.0f);

  // A full queue drops triggers instead of blocking.
  for (int i = 0; i < 200; ++i) mixer.trigger(id);
  mixer.render(out.data(), 1);
  CHECK(mixer.stats().dropped_triggers > 0);

  // Output is clipped to [-1, 1].
  std::vector<float> loud(10, 4.0f);
  mixer.set_music(loud.data(), loud.size());
  mixer.render(out.data(), 10);
  for (float v : out) CHECK(v == 1.0f);
}

// The music and the hit sounds have their own volume, and the master gain
// multiplies both.
void test_mixer_gains() {
  std::vector<float> music(10, 1.0f);
  std::vector<float> click(2, 1.0f);
  Mixer mixer(48000, 1);
  mixer.set_music(music.data(), music.size());
  const int id = mixer.add_sample(click.data(), click.size());

  std::vector<float> out(4, -1.0f);
  mixer.set_master_gain(1.0f);
  mixer.set_music_gain(0.5f);
  mixer.set_sample_gain(0.25f);
  mixer.render(out.data(), 2);
  CHECK(out[0] == 0.5f);

  mixer.trigger(id, 1.0f);
  std::vector<float> with_click(4, -1.0f);
  mixer.render(with_click.data(), 4);
  // The music at half and the click at a quarter on top of it. The click is
  // two frames long.
  CHECK(with_click[0] == 0.75f);
  CHECK(with_click[1] == 0.75f);
  CHECK(with_click[2] == 0.5f);
  CHECK(with_click[3] == 0.5f);

  // The master gain multiplies the sum.
  mixer.set_master_gain(0.5f);
  std::vector<float> quiet(2, -1.0f);
  mixer.render(quiet.data(), 2);
  CHECK(quiet[0] == 0.25f);
}

void test_ring_buffer() {
  SpscRing<int, 4> ring;
  int value = 0;
  CHECK(!ring.try_pop(value));
  for (int i = 0; i < 4; ++i) CHECK(ring.try_push(i));
  CHECK(!ring.try_push(4));
  for (int i = 0; i < 4; ++i) {
    CHECK(ring.try_pop(value));
    CHECK_EQ(value, i);
  }
  CHECK(!ring.try_pop(value));
  // The indices keep growing without wrapping into each other.
  for (int round = 0; round < 1000; ++round) {
    CHECK(ring.try_push(round));
    CHECK(ring.try_pop(value));
    CHECK_EQ(value, round);
  }
}

}  // namespace

int main() {
  struct Test {
    const char* name;
    void (*run)();
  };
  const Test tests[] = {
      {"parse_osu", test_parse_osu},
      {"parse_osu_rejects_other_modes", test_parse_osu_rejects_other_modes},
      {"demo_chart", test_demo_chart},
      {"default_column_selection", test_default_column_selection},
      {"select_columns", test_select_columns},
      {"seven_column_chart_plays_on_four_lanes", test_seven_column_chart_plays_on_four_lanes},
      {"playfield_lane_geometry", test_playfield_lane_geometry},
      {"playfield_slide", test_playfield_slide},
      {"zip_reader", test_zip_reader},
      {"zip_reader_long_codes_and_blocks", test_zip_reader_long_codes_and_blocks},
      {"judge_windows", test_judge_windows},
      {"judge_delta_and_score", test_judge_delta_and_score},
      {"judge_early_press_does_not_consume", test_judge_early_press_does_not_consume},
      {"judge_miss_grace", test_judge_miss_grace},
      {"judge_holds", test_judge_holds},
      {"judge_chords", test_judge_chords},
      {"session_orders_inputs_by_time", test_session_orders_inputs_by_time},
      {"autoplay_is_frame_rate_independent", test_autoplay_is_frame_rate_independent},
      {"imperfect_replay_is_frame_rate_independent", test_imperfect_replay_is_frame_rate_independent},
      {"replay_save_load", test_replay_save_load},
      {"replay_loads_crlf", test_replay_loads_crlf},
      {"replay_rejects_damaged_lines", test_replay_rejects_damaged_lines},
      {"song_clock_tracks_samples", test_song_clock_tracks_samples},
      {"song_clock_is_monotonic_under_jitter", test_song_clock_is_monotonic_under_jitter},
      {"song_clock_snaps_and_freezes", test_song_clock_snaps_and_freezes},
      {"mixer", test_mixer},
      {"mixer_gains", test_mixer_gains},
      {"ring_buffer", test_ring_buffer},
  };
  for (const Test& test : tests) {
    const int before = g_failures;
    test.run();
    std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", test.name);
  }
  std::printf("%d checks, %d failures\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
