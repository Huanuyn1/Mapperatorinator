// Tests for the parts of the presentation layer that need neither SDL nor a
// window: what the picture knows about the notes, the geometry of the lanes,
// the shapes the picture is drawn with and the width of its text.
//
// These are the parts that used to have no tests at all, and they are the
// parts where a mistake shows up as "the game does not feel like I hit it".
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <sstream>
#include <string>
#include <vector>

#include "app/font_metrics.hpp"
#include "app/game/melody.hpp"
#include "app/game/road.hpp"
#include "app/game/spectrum.hpp"
#include "app/key_sound.hpp"
#include "app/geometry.hpp"
#include "app/note_states.hpp"
#include "core/chart.hpp"
#include "core/judge.hpp"
#include "core/time.hpp"
#include "platform/playfield.hpp"

using namespace harker;
using namespace harker::app;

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

// Whether two numbers are the same to within the rounding of a few
// multiplications.
bool near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

const SongTime kSecond = kMicrosPerSecond;

Chart chart_of(std::initializer_list<Note> notes, int lanes = 4) {
  Chart chart;
  chart.lanes = lanes;
  chart.notes = notes;
  return chart;
}

// A chart with a tap, a hold and a second tap.
Chart sample_chart() {
  return chart_of({
      Note{1 * kSecond, 1 * kSecond, 0},
      Note{2 * kSecond, 3 * kSecond, 1},  // a hold
      Note{4 * kSecond, 4 * kSecond, 2},
  });
}

Judgement judgement_of(std::uint32_t note, Grade grade, bool tail = false) {
  Judgement j;
  j.note = note;
  j.grade = grade;
  j.tail = tail;
  return j;
}

// --- note states ------------------------------------------------------------

void test_note_states_start_pending() {
  const Chart chart = sample_chart();
  const std::vector<Judgement> results;
  NoteStates states;
  compute_note_states(chart, results, 0, &states);
  CHECK_EQ(states.state.size(), std::size_t{3});
  for (std::size_t i = 0; i < states.state.size(); ++i) {
    CHECK(states.state[i] == NoteState::Pending);
    CHECK(!states.tail_on_the_way[i]);
  }
}

void test_note_states_tap_hit_and_miss() {
  const Chart chart = sample_chart();
  const std::vector<Judgement> results = {
      judgement_of(0, Grade::Perfect),
      judgement_of(2, Grade::Miss),
  };
  NoteStates states;
  compute_note_states(chart, results, 4 * kSecond, &states);
  CHECK(states.state[0] == NoteState::Hit);
  CHECK(states.state[1] == NoteState::Pending);
  CHECK(states.state[2] == NoteState::Missed);
  CHECK(!states.tail_on_the_way[0]);
  CHECK(!states.tail_on_the_way[2]);
}

void test_note_states_hold_head_hit() {
  const Chart chart = sample_chart();
  const std::vector<Judgement> results = {judgement_of(1, Grade::Great)};
  NoteStates states;
  // The head was hit; the tail is still held.
  compute_note_states(chart, results, 2 * kSecond, &states);
  CHECK(states.state[1] == NoteState::Holding);
  CHECK(states.tail_on_the_way[1]);
}

void test_note_states_hold_tail_judged() {
  const Chart chart = sample_chart();
  const std::vector<Judgement> results = {
      judgement_of(1, Grade::Great),
      judgement_of(1, Grade::Great, /*tail=*/true),
  };
  NoteStates states;
  compute_note_states(chart, results, 3 * kSecond, &states);
  CHECK(states.state[1] == NoteState::Hit);
  CHECK(!states.tail_on_the_way[1]);
}

void test_note_states_hold_missed_keeps_tail_until_its_time_is_over() {
  const Chart chart = sample_chart();
  const std::vector<Judgement> results = {judgement_of(1, Grade::Miss)};
  NoteStates states;
  // The hold ends at 3 s. Before that its dead tail is still on the field.
  compute_note_states(chart, results, 2 * kSecond, &states);
  CHECK(states.state[1] == NoteState::Missed);
  CHECK(states.tail_on_the_way[1]);
  // After that it is gone.
  compute_note_states(chart, results, 3 * kSecond + 1, &states);
  CHECK(states.state[1] == NoteState::Missed);
  CHECK(!states.tail_on_the_way[1]);
}

void test_note_states_held_tail_stays_while_held() {
  const Chart chart = sample_chart();
  const std::vector<Judgement> results = {judgement_of(1, Grade::Perfect)};
  NoteStates states;
  // The hold ends at 3 s, but it is still held: the tail stays on the field.
  compute_note_states(chart, results, 5 * kSecond, &states);
  CHECK(states.state[1] == NoteState::Holding);
  CHECK(states.tail_on_the_way[1]);
}

// The heart of it: the result depends only on the chart, the judgements and
// the song time. Nothing is carried over from the last call, so a frame that
// was skipped, a song that changed or a judgement that arrived late cannot
// leave the picture out of step.
void test_note_states_carry_nothing_between_calls() {
  const Chart chart = sample_chart();
  NoteStates states;

  const std::vector<Judgement> first = {judgement_of(0, Grade::Perfect)};
  compute_note_states(chart, first, 1 * kSecond, &states);
  CHECK(states.state[0] == NoteState::Hit);

  // A later frame with the same judgements says the same thing.
  NoteStates again;
  compute_note_states(chart, first, 1 * kSecond, &again);
  CHECK(again.state == states.state);

  // A different song starts from scratch: with no judgements of its own, its
  // notes are pending whatever the last song had.
  const Chart other = chart_of({Note{0, 0, 0}});
  const std::vector<Judgement> none;
  compute_note_states(other, none, 1 * kSecond, &states);
  CHECK_EQ(states.state.size(), std::size_t{1});
  CHECK(states.state[0] == NoteState::Pending);
}

void test_note_states_ignore_judgements_outside_the_chart() {
  const Chart chart = sample_chart();
  const std::vector<Judgement> results = {judgement_of(99, Grade::Perfect)};
  NoteStates states;
  compute_note_states(chart, results, 0, &states);
  for (std::size_t i = 0; i < states.state.size(); ++i) {
    CHECK(states.state[i] == NoteState::Pending);
  }
}

// --- the lanes --------------------------------------------------------------

void test_playfield_lanes_are_flat() {
  platform::Playfield field;
  field.width = 1280;
  field.lanes = 4;
  field.lane_width = 176.0f;
  field.lane_gap = 88.0f;

  // The lanes are centred, with the gap between the two halves.
  const float left = field.field_x();
  const float right = left + field.field_width();
  CHECK_EQ(left, (1280.0f - (176.0f * 4.0f + 88.0f)) / 2.0f);
  CHECK_EQ(right, 1280.0f - left);

  // The left edge of each lane.
  CHECK_EQ(field.lane_x(0), left);
  CHECK_EQ(field.lane_x(1), left + 176.0f);
  CHECK_EQ(field.lane_x(2), left + 176.0f * 2.0f + 88.0f);
  CHECK_EQ(field.lane_x(3), left + 176.0f * 3.0f + 88.0f);

  // A point in the middle of a lane is that lane, and the height does not
  // matter: the lanes are flat.
  for (float y : {0.0f, 100.0f, 300.0f, 719.0f}) {
    CHECK_EQ(field.lane_at(left + 10.0f, y), 0);
    CHECK_EQ(field.lane_at(left + 176.0f + 10.0f, y), 1);
    CHECK_EQ(field.lane_at(left + 176.0f * 2.0f + 88.0f + 10.0f, y), 2);
    CHECK_EQ(field.lane_at(left + 176.0f * 3.0f + 88.0f + 10.0f, y), 3);
  }
}

void test_playfield_gap_belongs_to_the_nearer_lane() {
  platform::Playfield field;
  field.width = 1280;
  field.lanes = 4;
  field.lane_width = 176.0f;
  field.lane_gap = 88.0f;
  const float left = field.field_x();
  const float gap_middle = left + 176.0f * 2.0f + 88.0f / 2.0f;

  // The middle of the gap is the edge between the two: it belongs to the lane
  // on the right.
  CHECK_EQ(field.lane_at(gap_middle), 2);
  // Just before the middle it belongs to the lane on the left.
  CHECK_EQ(field.lane_at(gap_middle - 1.0f), 1);
  // Outside the lanes is the nearest lane.
  CHECK_EQ(field.lane_at(0.0f), 0);
  CHECK_EQ(field.lane_at(1279.0f), 3);
}

void test_playfield_slide_needs_to_pass_the_edge() {
  platform::Playfield field;
  field.width = 1280;
  field.lanes = 4;
  field.lane_width = 176.0f;
  field.lane_gap = 88.0f;
  const float left = field.field_x();

  // A finger resting on the edge of a lane stays on it.
  const float edge = left + 176.0f;
  CHECK_EQ(field.lane_at(edge, /*stay=*/0, /*margin=*/10.0f), 0);
  // Only once it has gone past the edge by the margin does it change.
  CHECK_EQ(field.lane_at(edge + 10.0f, /*stay=*/0, /*margin=*/10.0f), 1);
}

// --- shapes -----------------------------------------------------------------

using geometry::Vec2;

void test_polygon_triangles_are_clockwise() {
  // A square whose corners go clockwise on the screen, and the same square
  // the other way round.
  const Vec2 clockwise[4] = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};
  const Vec2 other_way[4] = {{0, 0}, {0, 10}, {10, 10}, {10, 0}};
  CHECK(geometry::signed_area(clockwise, 4) > 0.0f);
  CHECK(geometry::signed_area(other_way, 4) < 0.0f);

  // Four corners are two triangles, both clockwise, that add up to the
  // square.
  Vec2 out[6];
  CHECK_EQ(geometry::convex_triangles(clockwise, 4, out), std::size_t{6});
  CHECK(geometry::signed_area(out, 3) > 0.0f);
  CHECK(geometry::signed_area(out + 3, 3) > 0.0f);
  CHECK_EQ(geometry::signed_area(out, 3) + geometry::signed_area(out + 3, 3), 100.0f);

  // Corners passed the other way round give the very same triangles: the
  // order of the output does not depend on the order of the input.
  Vec2 same[6];
  CHECK_EQ(geometry::convex_triangles(other_way, 4, same), std::size_t{6});
  for (std::size_t i = 0; i < 6; ++i) CHECK(same[i] == out[i]);

  // A triangle is one triangle; fewer than three corners are nothing.
  Vec2 three[3];
  CHECK_EQ(geometry::convex_triangles(clockwise, 3, three), std::size_t{3});
  CHECK_EQ(geometry::convex_triangles(clockwise, 2, out), std::size_t{0});
}

void test_line_quad_endpoints() {
  // A 1px rule from (10, 20) to (110, 20): a rectangle 100 wide and 1 high,
  // clockwise from its top left corner.
  const auto flat = geometry::line_quad({10, 20}, {110, 20}, 1.0f);
  CHECK(flat[0] == (Vec2{10, 19.5f}));
  CHECK(flat[1] == (Vec2{110, 19.5f}));
  CHECK(flat[2] == (Vec2{110, 20.5f}));
  CHECK(flat[5] == (Vec2{10, 20.5f}));
  CHECK_EQ(geometry::signed_area(flat.data(), 3) + geometry::signed_area(flat.data() + 3, 3), 100.0f);

  // The same rule turned upright: 1 wide and 100 high.
  const auto upright = geometry::line_quad({20, 10}, {20, 110}, 1.0f);
  CHECK(upright[0] == (Vec2{20.5f, 10}));
  CHECK(upright[1] == (Vec2{20.5f, 110}));
  CHECK(upright[2] == (Vec2{19.5f, 110}));
  CHECK(upright[5] == (Vec2{19.5f, 10}));

  // A slanted line: it runs from `a` to `b`, it is `thickness` across, and
  // its two long sides are the same length as the line.
  const Vec2 a{0, 0};
  const Vec2 b{30, 40};  // 50 long
  const auto slanted = geometry::line_quad(a, b, 2.0f);
  CHECK(near(geometry::signed_area(slanted.data(), 3) + geometry::signed_area(slanted.data() + 3, 3),
             100.0f));
  CHECK(near(std::hypot(slanted[1].x - slanted[0].x, slanted[1].y - slanted[0].y), 50.0f));
  CHECK(near(std::hypot(slanted[5].x - slanted[0].x, slanted[5].y - slanted[0].y), 2.0f));
  // Its middle is the middle of the line.
  CHECK(near((slanted[0].x + slanted[2].x) / 2.0f, 15.0f));
  CHECK(near((slanted[0].y + slanted[2].y) / 2.0f, 20.0f));

  // A line with no length is a point.
  const auto point = geometry::line_quad({5, 5}, {5, 5}, 1.0f);
  for (const Vec2& corner : point) CHECK(corner == (Vec2{5, 5}));
}

void test_cut_block_corners() {
  // A block 200 wide and 40 high at (100, 50), cut by 40 at each end: a
  // parallelogram, clockwise from its top left corner.
  const auto block = geometry::cut_block({100, 50}, 200.0f, 40.0f, 40.0f);
  CHECK(block[0] == (Vec2{140, 50}));
  CHECK(block[1] == (Vec2{300, 50}));
  CHECK(block[2] == (Vec2{260, 90}));
  CHECK(block[3] == (Vec2{100, 90}));
  CHECK(geometry::signed_area(block.data(), 4) > 0.0f);
  // The two slanted ends are parallel and the same length: a cut at 45
  // degrees, since each is as far in as the block is high.
  CHECK_EQ(block[0].x - block[3].x, 40.0f);
  CHECK_EQ(block[1].x - block[2].x, 40.0f);
  // What the cuts took off: two triangles of 40 by 40.
  CHECK_EQ(geometry::signed_area(block.data(), 4), 200.0f * 40.0f - 40.0f * 40.0f);

  // A cut wider than half the block would make the ends cross: it is held
  // to half the width.
  const auto held = geometry::cut_block({0, 0}, 100.0f, 40.0f, 80.0f);
  CHECK(held[0] == (Vec2{50, 0}));
  CHECK(held[2] == (Vec2{50, 40}));

  // The mark of the selected item: a triangle that points right.
  const auto mark = geometry::triangle_right({10, 10}, 20.0f, 20.0f);
  CHECK(mark[0] == (Vec2{10, 10}));
  CHECK(mark[1] == (Vec2{30, 20}));
  CHECK(mark[2] == (Vec2{10, 30}));
  CHECK_EQ(geometry::signed_area(mark.data(), 3), 200.0f);
}

void test_road_perspective() {
  // The road of the playfield: 1280 wide, from y = 104 down to the line at
  // y = 576, 42% as wide at its far end, which is 560 road units away.
  const game::Road road = game::Road::make(1280.0f, 104.0f, 576.0f, 0.42f, 560.0f);
  // At the line the road is full size and exactly where the line is.
  CHECK_EQ(road.scale_at(0.0f), 1.0f);
  CHECK(near(road.y_of(0.0f), 576.0f));
  CHECK_EQ(road.x_of(300.0f, 0.0f), 300.0f);
  // Its far end is where the field starts, and as narrow as it was asked for.
  CHECK(near(road.y_of(560.0f), 104.0f));
  CHECK(near(road.scale_at(560.0f), 0.42f));
  // Further away is higher on the screen and narrower; the middle stays put.
  CHECK(road.y_of(100.0f) > road.y_of(200.0f));
  CHECK(road.scale_at(100.0f) > road.scale_at(200.0f));
  CHECK_EQ(road.x_of(640.0f, 300.0f), 640.0f);
  CHECK(road.x_of(100.0f, 300.0f) > 100.0f);
  // The vanishing point is above the picture.
  CHECK(road.vanish_y < 0.0f);
  CHECK(road.y_of(1.0e9f) < 0.0f);
}

// --- the width of text ------------------------------------------------------

// The monospace face of the menu, with both Chinese atlases.
font_metrics::Face mono_face() {
  static const font_metrics::CjkIndex cjk(kAtlasCjk);
  static const font_metrics::CjkIndex cjk_big(kAtlasCjkBig);
  font_metrics::Face face;
  face.ascii = &kAtlasMono;
  face.cjk = &cjk;
  face.cjk_big = &cjk_big;
  return face;
}

void test_measure_does_not_scale_chinese_twice() {
  const font_metrics::Face face = mono_face();
  // Every glyph of the monospace face is 7 pixels wide.
  CHECK_EQ(font_metrics::line_width(face, "AB", 1.0f), 14.0f);
  CHECK_EQ(font_metrics::line_width(face, "AB", 2.0f), 28.0f);

  // "字" is not in the big atlas, so it is drawn from the small one at
  // every scale: 14 pixels at scale 1, and twice that at scale 2. The width
  // it is measured at has to be the width it is drawn at.
  std::string_view text = "字";
  CHECK_EQ(font_metrics::take_code_point(text), std::uint32_t{0x5B57});
  CHECK(text.empty());
  CHECK(face.cjk_big->find(0x5B57) < 0);
  const float drawn_at_1 = font_metrics::glyph(face, 0x5B57, 1.0f).advance;
  CHECK_EQ(drawn_at_1, 14.0f);
  CHECK_EQ(font_metrics::line_width(face, "字", 1.0f), drawn_at_1);
  CHECK_EQ(font_metrics::line_width(face, "字", 2.0f), drawn_at_1 * 2.0f);

  // "开" is in the big atlas, which large text takes its glyphs from. Its
  // cell is 28 pixels and is drawn at half that per unit of scale, so it is
  // as wide at scale 2 as the small one is at scale 1.
  CHECK(face.cjk_big->find(0x5F00) >= 0);
  CHECK(font_metrics::glyph(face, 0x5F00, 2.0f).atlas == font_metrics::Atlas::CjkBig);
  CHECK(font_metrics::glyph(face, 0x5F00, 1.0f).atlas == font_metrics::Atlas::Cjk);
  CHECK_EQ(font_metrics::line_width(face, "开", 2.0f), font_metrics::line_width(face, "开", 1.0f) * 2.0f);

  // A face whose Latin glyphs are bigger than the cells of its Chinese
  // atlas draws them larger: the width follows.
  font_metrics::Face hud = mono_face();
  hud.cjk_scale = 22.0f / 14.0f;
  CHECK(near(font_metrics::line_width(hud, "字", 2.0f), 14.0f * (22.0f / 14.0f) * 2.0f));

  // A character no atlas has takes up nothing.
  CHECK_EQ(font_metrics::line_width(face, "中", 1.0f), 14.0f);
}

void test_measure_spacing_adds_one_gap_per_glyph() {
  const float spacing = 0.35f;
  const font_metrics::Face face = mono_face();
  const float glyph = 7.0f;  // every glyph of the monospace face

  // Without spacing, "A B" is one glyph wider than "AB".
  CHECK_EQ(font_metrics::line_width(face, "A B", 2.0f) - font_metrics::line_width(face, "AB", 2.0f),
           glyph * 2.0f);
  // With spacing it is wider by exactly one glyph and one gap more.
  CHECK(near(font_metrics::line_width(face, "A B", 2.0f, spacing) -
                 font_metrics::line_width(face, "AB", 2.0f, spacing),
             (glyph + spacing * glyph) * 2.0f));
  // A line of n glyphs is n glyphs and n - 1 gaps: nothing trails the last
  // one, so a line centred on its measured width is centred.
  CHECK(near(font_metrics::line_width(face, "ABC", 2.0f, spacing),
             (3.0f * glyph + 2.0f * spacing * glyph) * 2.0f));

  // The gap follows each glyph's own advance, not a fixed number of pixels:
  // in the playfield's face 'B' is wider than 'A', and "BA" is wider than
  // "AB" by the difference in their gaps as well as in their glyphs.
  font_metrics::Face hud = mono_face();
  hud.ascii = &kAtlasHud;
  const float a = static_cast<float>(kAtlasHud.advance['A' - kAtlasFirst]);
  const float b = static_cast<float>(kAtlasHud.advance['B' - kAtlasFirst]);
  CHECK_EQ(a, 14.0f);
  CHECK_EQ(b, 15.0f);
  CHECK(near(font_metrics::line_width(hud, "AB", 1.0f, spacing), a + spacing * a + b));
  CHECK(near(font_metrics::line_width(hud, "BA", 1.0f, spacing), b + spacing * b + a));

  // The built-in face has no atlas: every byte is a glyph 8 pixels wide.
  const font_metrics::Face built_in{};
  CHECK_EQ(font_metrics::line_width(built_in, "AB", 2.0f, spacing), 8.0f * 2.0f * (2.0f + spacing));
  CHECK_EQ(font_metrics::line_width(built_in, "", 2.0f, spacing), 0.0f);
}

// --- what the music is doing --------------------------------------------------

// One second of a tone at `hz`, half as loud as it can be.
std::vector<float> tone(float hz) {
  constexpr int kRate = 48000;
  std::vector<float> music(kRate);
  for (std::size_t i = 0; i < music.size(); ++i) {
    music[i] = 0.5f * std::sin(2.0f * 3.14159265f * hz * static_cast<float>(i) / static_cast<float>(kRate));
  }
  return music;
}

// A tone is found in its own band and in no other: the picture follows the
// bass with the bass and the treble with the treble.
void test_spectrum_finds_the_band_of_a_tone() {
  constexpr int kRate = 48000;
  const auto levels = [&](float hz) {
    const std::vector<float> music = tone(hz);
    game::Spectrum spectrum;
    spectrum.update(music.data(), music.size(), kRate, 500'000, 1.0f / 60.0f);
    return std::array<float, 3>{spectrum.bass(), spectrum.mid(), spectrum.treble()};
  };
  const auto bass = levels(60.0f);
  CHECK(bass[0] > 0.5f);
  CHECK(bass[1] < 0.02f);
  CHECK(bass[2] < 0.02f);
  const auto mid = levels(1000.0f);
  CHECK(mid[1] > 0.5f);
  CHECK(mid[0] < 0.02f);
  CHECK(mid[2] < 0.02f);
  const auto treble = levels(8000.0f);
  CHECK(treble[2] > 0.5f);
  CHECK(treble[0] < 0.02f);
  CHECK(treble[1] < 0.02f);
}

// The narrow bands put a tone in the one band that holds its pitch, and
// leave the bands around it quiet: a ray is as long as its own band.
void test_spectrum_bands_hold_one_tone_each() {
  constexpr int kRate = 48000;
  const std::vector<float> music = tone(1000.0f);
  game::Spectrum spectrum;
  spectrum.update(music.data(), music.size(), kRate, 500'000, 1.0f / 60.0f);
  const auto& bands = spectrum.bands();
  std::size_t loudest = 0;
  for (std::size_t b = 1; b < bands.size(); ++b) {
    if (bands[b] > bands[loudest]) loudest = b;
  }
  // 1000 Hz is the 19th band of 32, counted from 40 Hz.
  CHECK(loudest >= 17 && loudest <= 20);
  CHECK(bands[loudest] > 0.5f);
  CHECK(bands[0] < 0.02f);
  CHECK(bands[bands.size() - 1] < 0.02f);
  // With nothing to read, every band comes down.
  for (int i = 0; i < 20; ++i) spectrum.update(nullptr, 0, kRate, 0, 0.25f);
  for (const float level : spectrum.bands()) CHECK(level < 0.01f);
}

// A level rises at once and falls slowly. When there is nothing to read the
// envelopes come down, a second and a half later they are gone, and the same
// samples give the same numbers.
void test_spectrum_falls_when_the_music_stops() {
  constexpr int kRate = 48000;
  const std::vector<float> music = tone(60.0f);
  game::Spectrum spectrum;
  spectrum.update(music.data(), music.size(), kRate, 500'000, 1.0f / 60.0f);
  const float loud = spectrum.bass();
  CHECK(loud > 0.5f);
  spectrum.update(nullptr, 0, kRate, 0, 0.25f);
  CHECK(spectrum.bass() < loud);
  CHECK(spectrum.bass() > 0.0f);
  for (int i = 0; i < 6; ++i) spectrum.update(nullptr, 0, kRate, 0, 0.25f);
  CHECK(spectrum.bass() < 0.01f);
  CHECK(spectrum.treble() < 0.01f);

  game::Spectrum again;
  again.update(music.data(), music.size(), kRate, 500'000, 1.0f / 60.0f);
  CHECK_EQ(again.bass(), loud);
  again.reset();
  CHECK_EQ(again.bass(), 0.0f);
  CHECK_EQ(again.rms(), 0.0f);
}

// --- the sound of the keys ---------------------------------------------------

constexpr int kKeyRate = 48000;

// `seconds` of a sine at `hz`, `level` as loud as it may be.
std::vector<float> sine(float hz, float seconds, float level = 0.5f) {
  std::vector<float> out(static_cast<std::size_t>(seconds * kKeyRate));
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = level * std::sin(2.0f * 3.14159265f * hz * static_cast<float>(i) / kKeyRate);
  }
  return out;
}

// Something the keys do at a frame of the render.
struct KeyAction {
  int frame;
  int lane;
  bool down;
  bool completed;
};

// Plays `actions` over `frames` the way the game does: the game thread acts,
// then the audio thread renders a block. Returns the energy that came out,
// and the loudest sample when `peak` is given.
float play_keys(KeySound& keys, const std::vector<KeyAction>& actions, int frames,
                float* peak = nullptr) {
  constexpr int kBlock = 64;
  std::vector<float> out(static_cast<std::size_t>(kBlock) * 2);
  float energy = 0.0f;
  float loudest = 0.0f;
  std::size_t next = 0;
  for (int frame = 0; frame < frames; frame += kBlock) {
    while (next < actions.size() && actions[next].frame < frame + kBlock) {
      const KeyAction& a = actions[next++];
      const SongTime at = static_cast<SongTime>(a.frame) * 1'000'000 / kKeyRate;
      if (a.down) {
        keys.press(a.lane, at);
      } else {
        keys.release(a.lane, a.completed, at);
      }
    }
    std::fill(out.begin(), out.end(), 0.0f);
    keys.render(out.data(), kBlock);
    for (const float s : out) {
      energy += s * s;
      loudest = std::max(loudest, std::fabs(s));
    }
  }
  if (peak != nullptr) *peak = loudest;
  return energy;
}

// A player for the two samples; `plain` turns the rules off.
void set_up(KeySound& keys, const std::vector<float>& press, const std::vector<float>& end,
            bool plain = false) {
  keys.set_press_sample(press.data(), press.size());
  keys.set_end_sample(end.data(), end.size());
  keys.set_plain(plain);
}

// Every press sounds, at the same level whatever is on the lane. A release
// sounds only when it carries a hold to its end, and then it is the second
// sound.
void test_key_sound_every_press_sounds() {
  const std::vector<float> press = sine(1000.0f, 0.06f, 0.25f);
  const std::vector<float> end = sine(2000.0f, 0.06f, 0.25f);
  KeySound keys(kKeyRate, 2, kGameLanes);
  set_up(keys, press, end);
  const float energy = play_keys(keys, {{0, 0, true, false}}, 4800);
  CHECK(energy > 0.0f);
  CHECK_EQ(keys.stats().voices_started, 1u);
  {
    KeySound other(kKeyRate, 2, kGameLanes);
    set_up(other, press, end);
    play_keys(other, {{0, 0, true, false}, {2400, 0, false, true}}, 4800);
    CHECK_EQ(other.stats().voices_started, 2u);
    KeySound third(kKeyRate, 2, kGameLanes);
    set_up(third, press, end);
    play_keys(third, {{0, 0, true, false}, {2400, 0, false, false}}, 4800);
    CHECK_EQ(third.stats().voices_started, 1u);
  }
}

// A key that is already down cannot go down again: the second press is the
// switch bouncing, and is not heard.
void test_key_sound_ignores_a_bounce() {
  const std::vector<float> press = sine(1000.0f, 0.06f, 0.25f);
  const std::vector<float> end = sine(2000.0f, 0.06f, 0.25f);
  KeySound keys(kKeyRate, 2, kGameLanes);
  set_up(keys, press, end);
  const float once = play_keys(keys, {{0, 1, true, false}}, 4800);
  KeySound twice(kKeyRate, 2, kGameLanes);
  set_up(twice, press, end);
  const float bounced = play_keys(twice, {{0, 1, true, false}, {480, 1, true, false}}, 4800);
  CHECK_EQ(twice.stats().voices_started, 1u);
  CHECK(near(once, bounced));
  // With a release in between it is a second press, and sounds.
  KeySound again(kKeyRate, 2, kGameLanes);
  set_up(again, press, end);
  play_keys(again, {{0, 1, true, false}, {480, 1, false, false}, {960, 1, true, false}}, 4800);
  CHECK_EQ(again.stats().voices_started, 2u);
}

// Keys pressed together are one chord: thicker than one key, but not as loud
// as two keys at full level. Without the rules, the same two presses stack.
void test_key_sound_chord_is_thicker_not_louder() {
  const std::vector<float> press = sine(1000.0f, 0.06f, 0.25f);
  const std::vector<float> end = sine(2000.0f, 0.06f, 0.25f);
  const std::vector<KeyAction> chord = {{0, 0, true, false}, {240, 3, true, false}};
  const std::vector<KeyAction> apart = {{0, 0, true, false}, {9600, 3, true, false}};
  KeySound one(kKeyRate, 2, kGameLanes);
  set_up(one, press, end);
  const float single = play_keys(one, {{0, 0, true, false}}, 14400);
  KeySound together(kKeyRate, 2, kGameLanes);
  set_up(together, press, end);
  const float chord_energy = play_keys(together, chord, 14400);
  KeySound separate(kKeyRate, 2, kGameLanes);
  set_up(separate, press, end);
  const float apart_energy = play_keys(separate, apart, 14400);
  CHECK_EQ(together.stats().voices_started, 2u);
  CHECK(chord_energy > single * 1.1f);
  CHECK(chord_energy < apart_energy * 0.9f);

  KeySound plain_together(kKeyRate, 2, kGameLanes);
  set_up(plain_together, press, end, true);
  const float plain_chord = play_keys(plain_together, chord, 14400);
  KeySound plain_separate(kKeyRate, 2, kGameLanes);
  set_up(plain_separate, press, end, true);
  const float plain_apart = play_keys(plain_separate, apart, 14400);
  CHECK(plain_chord > plain_apart * 1.3f);
}

// A key pressed again while its own sound is still ringing cuts it short, so
// that a fast run does not pile up tails.
void test_key_sound_cuts_its_own_tail() {
  const std::vector<float> press(24000, 0.25f);  // half a second
  const std::vector<float> end(24000, 0.25f);
  KeySound keys(kKeyRate, 2, kGameLanes);
  set_up(keys, press, end);
  play_keys(keys, {{0, 2, true, false}, {2400, 2, false, false}, {4800, 2, true, false}}, 9600);
  // The first sound is gone by now; only the second is still ringing.
  CHECK_EQ(keys.stats().voices, 1u);
  // A press on another lane leaves it alone.
  KeySound other(kKeyRate, 2, kGameLanes);
  set_up(other, press, end);
  play_keys(other, {{0, 2, true, false}, {4800, 1, true, false}}, 9600);
  CHECK_EQ(other.stats().voices, 2u);
}

// Each lane has its own pitch, so that four keys are not one key four times.
void test_key_sound_lanes_have_their_own_pitch() {
  const std::vector<float> press = sine(1000.0f, 0.06f, 0.25f);
  const std::vector<float> end = sine(2000.0f, 0.06f, 0.25f);
  const auto crossings = [&](int lane) {
    KeySound keys(kKeyRate, 1, kGameLanes);
    keys.set_press_sample(press.data(), press.size());
    keys.set_end_sample(end.data(), end.size());
    std::vector<float> out(2880);
    keys.press(lane, 0);
    keys.render(out.data(), out.size());
    int count = 0;
    for (std::size_t i = 1; i < out.size(); ++i) {
      if ((out[i - 1] < 0.0f) != (out[i] < 0.0f)) ++count;
    }
    return count;
  };
  const int left = crossings(0);
  const int right = crossings(3);
  CHECK(left > 100);
  CHECK(right > left + 2);
}

// The keys are mixed to be heard over the music: at full volume one key comes
// out near full scale, and a chord of four is held under it by the limiter.
// Over music at the default volumes the sum is bent, never past full scale.
void test_key_sound_is_loud_but_never_clips() {
  const std::vector<float> press = sine(1000.0f, 0.06f, 0.9f);  // as loud as the file is
  const std::vector<float> end = sine(2000.0f, 0.06f, 0.9f);
  float single_peak = 0.0f;
  KeySound keys(kKeyRate, 2, kGameLanes);
  set_up(keys, press, end);
  play_keys(keys, {{0, 1, true, false}}, 4800, &single_peak);
  CHECK(single_peak > 0.85f);
  CHECK(single_peak < 1.0f);
  float chord_peak = 0.0f;
  KeySound chord(kKeyRate, 2, kGameLanes);
  set_up(chord, press, end);
  play_keys(chord,
            {{0, 0, true, false}, {48, 1, true, false}, {96, 2, true, false}, {144, 3, true, false}},
            4800, &chord_peak);
  CHECK(chord_peak > single_peak);
  CHECK(chord_peak <= 1.0f);

  // The same key over music at the loudest the default volumes let it be.
  KeySound over(kKeyRate, 2, kGameLanes);
  set_up(over, press, end);
  over.set_master_gain(0.8f);
  over.set_gain(0.7f);
  std::vector<float> mix(4800 * 2, 0.8f);
  over.press(1, 0);
  over.render(mix.data(), 4800);
  KeySound::limit(mix.data(), mix.size());
  float mix_peak = 0.0f;
  for (const float s : mix) mix_peak = std::max(mix_peak, std::fabs(s));
  CHECK(mix_peak > 0.8f);
  CHECK(mix_peak <= 1.0f);
  // And the limiter leaves a mix that is not loud as it is.
  std::vector<float> quiet(16, 0.8f);
  KeySound::limit(quiet.data(), quiet.size());
  CHECK(quiet[0] == 0.8f);
  CHECK(quiet[15] == 0.8f);
}

// What the melody makes of a line that moves: the song sits at `home_hz` for
// a while, so that its register settles, and then the line moves to `hz`.
// What the key would take at that moment is returned.
KeySound::Tone melody_after(float home_hz, float hz, float level = 0.5f) {
  game::Spectrum spectrum;
  game::Melody melody;
  const int rate = 48000;
  const int seconds = 4;
  std::vector<float> music(static_cast<std::size_t>(rate) * seconds, 0.0f);
  const std::size_t home_end = static_cast<std::size_t>(rate) * 2;
  for (std::size_t i = 0; i < music.size(); ++i) {
    // The phase starts again where the line moves, so that the move is not
    // a click.
    const float t = i < home_end ? static_cast<float>(i) / rate
                                 : static_cast<float>(i - home_end) / rate;
    const float hz_now = i < home_end ? home_hz : hz;
    music[i] = level * std::sin(2.0f * 3.14159265f * hz_now * t);
  }
  // The spectrum reads the window that ends at the song's time.
  for (int step = 0; step < seconds * 60; ++step) {
    spectrum.update(music.data(), music.size(), rate, static_cast<SongTime>(step) * 16'667,
                    1.0f / 60.0f);
    melody.update(spectrum);
  }
  return melody.tone();
}

// The key follows the melody: a line that rises lifts the key with it, a
// line that falls takes it down, and it always lands on a note of the scale.
// Its volume follows the loudness of the song.
void test_melody_follows_the_music() {
  const KeySound::Tone same = melody_after(250.0f, 250.0f);
  const KeySound::Tone up = melody_after(250.0f, 3000.0f);
  const KeySound::Tone down = melody_after(3000.0f, 250.0f);
  CHECK(same.cents == 0.0f);
  CHECK(up.cents > 0.0f);
  CHECK(down.cents < 0.0f);
  CHECK(up.cents > down.cents);
  CHECK(std::fabs(up.cents) <= 1200.0f);
  CHECK(std::fabs(down.cents) <= 1200.0f);
  // Every pitch is a step of the pentatonic scale: a multiple of a hundred
  // cents, and one of the five steps of an octave.
  for (const KeySound::Tone tone : {same, up, down}) {
    const int cents = static_cast<int>(std::lround(tone.cents));
    CHECK(cents % 100 == 0);
    const int step = ((cents % 1200) + 1200) % 1200;
    CHECK(step == 0 || step == 200 || step == 400 || step == 700 || step == 900);
  }
  // The volume follows the loudness of the song.
  const KeySound::Tone quiet = melody_after(1000.0f, 1000.0f, 0.05f);
  const KeySound::Tone loud = melody_after(1000.0f, 1000.0f, 0.9f);
  CHECK(loud.gain > quiet.gain);
  CHECK(quiet.gain > 0.5f);
  CHECK(loud.gain <= 1.5f);
  // The style follows the melody too: a line that rises sharpens the key.
  CHECK(up.bright > down.bright);
  CHECK(same.bright >= 0.0f);
  CHECK(same.bright <= 1.0f);
}

// The key plays the tone it is given: the pitch it is shifted by, and how
// much louder it is.
void test_key_sound_follows_the_tone() {
  // The sample has to be longer than the window that is counted, or a
  // pitch that is shifted up simply runs out of sound sooner.
  const std::vector<float> press = sine(1000.0f, 0.2f, 0.25f);
  const std::vector<float> end = sine(2000.0f, 0.2f, 0.25f);
  const auto crossings = [&](float cents) {
    KeySound keys(kKeyRate, 1, kGameLanes);
    keys.set_press_sample(press.data(), press.size());
    keys.set_end_sample(end.data(), end.size());
    std::vector<float> out(2880);
    keys.press(1, 0, KeySound::Tone{cents, 1.0f});
    keys.render(out.data(), out.size());
    int count = 0;
    for (std::size_t i = 1; i < out.size(); ++i) {
      if ((out[i - 1] < 0.0f) != (out[i] < 0.0f)) ++count;
    }
    return count;
  };
  const int plain = crossings(0.0f);
  const int up = crossings(700.0f);
  const int down = crossings(-700.0f);
  CHECK(up > plain + 10);
  CHECK(down < plain - 10);

  // And the gain of the tone is the volume of the key.
  const auto energy = [&](float gain) {
    KeySound keys(kKeyRate, 2, kGameLanes);
    set_up(keys, press, end);
    std::vector<float> out(4800 * 2, 0.0f);
    keys.press(1, 0, KeySound::Tone{0.0f, gain});
    keys.render(out.data(), 4800);
    float sum = 0.0f;
    for (const float s : out) sum += s * s;
    return sum;
  };
  CHECK(energy(2.0f) > energy(1.0f) * 3.0f);
}

// The key changes its character with the music: the sharp layer is mixed in
// when the melody is high, and the key is only its round body when it is
// low. Without the layer at all the key is the same as it was.
void test_key_sound_changes_its_style() {
  const std::vector<float> press = sine(1000.0f, 0.2f, 0.25f);
  const std::vector<float> end = sine(2000.0f, 0.2f, 0.25f);
  const std::vector<float> bright = sine(4000.0f, 0.2f, 0.5f);
  const auto energy = [&](float level, bool with_layer) {
    KeySound keys(kKeyRate, 2, kGameLanes);
    set_up(keys, press, end);
    if (with_layer) keys.set_bright_sample(bright.data(), bright.size());
    std::vector<float> out(4800 * 2, 0.0f);
    keys.press(1, 0, KeySound::Tone{0.0f, 1.0f, level});
    keys.render(out.data(), 4800);
    float sum = 0.0f;
    for (const float s : out) sum += s * s;
    return sum;
  };
  // The sharp layer is there, and it is louder when the music asks for it.
  CHECK(energy(1.0f, true) > energy(0.0f, true) * 1.2f);
  CHECK(energy(0.0f, true) > 0.0f);
  // Without the layer the key is the same whatever the music says.
  CHECK(std::fabs(energy(1.0f, false) - energy(0.0f, false)) < energy(0.0f, false) * 0.01f);
}

// The key plays a piece of the music: the slice of the song that the press
// lands on, and that slice instead of the key's own sound.
void test_key_sound_plays_a_piece_of_the_music() {
  std::vector<float> music(48000);
  for (std::size_t i = 0; i < music.size(); ++i) {
    music[i] = 0.5f * std::sin(2.0f * 3.14159265f * 1000.0f * static_cast<float>(i) / 48000.0f);
  }
  // The slice is the music from that moment on.
  const KeySound::Sample slice =
      KeySound::sample_at(music.data(), music.size(), 48000, 500'000, 4320);
  CHECK(slice.data == music.data() + 24000);
  CHECK(slice.frames == 4320);
  // Silence, and a moment the song has not reached yet, give no slice.
  const std::vector<float> quiet(48000, 0.0f);
  CHECK(KeySound::sample_at(quiet.data(), quiet.size(), 48000, 500'000, 4320).frames == 0);
  CHECK(KeySound::sample_at(music.data(), music.size(), 48000, 5'000'000, 4320).frames == 0);
  CHECK(KeySound::sample_at(music.data(), music.size(), 48000, 0, 4320).frames == 0);

  // And the key plays that piece, at its pitch, instead of its own sound.
  const std::vector<float> press = sine(1000.0f, 0.2f, 0.25f);
  const std::vector<float> end = sine(2000.0f, 0.2f, 0.25f);
  const std::vector<float> piece = sine(4000.0f, 0.2f, 0.25f);
  const auto crossings = [&](bool sampled) {
    KeySound keys(kKeyRate, 1, kGameLanes);
    keys.set_press_sample(press.data(), press.size());
    keys.set_end_sample(end.data(), end.size());
    std::vector<float> out(2880);
    if (sampled) {
      keys.press(1, 0, KeySound::Tone{}, KeySound::Sample{piece.data(), piece.size()});
    } else {
      keys.press(1, 0);
    }
    keys.render(out.data(), out.size());
    int count = 0;
    for (std::size_t i = 1; i < out.size(); ++i) {
      if ((out[i - 1] < 0.0f) != (out[i] < 0.0f)) ++count;
    }
    return count;
  };
  const int own = crossings(false);
  const int sampled = crossings(true);
  // A sine crosses zero twice a cycle: 1000 Hz over 60 ms is 120 crossings.
  CHECK(own > 100);
  CHECK(own < 200);
  CHECK(sampled > own * 2);  // the piece's 4000 Hz instead
}

}  // namespace

int main() {
  struct Test {
    const char* name;
    void (*run)();
  };
  const Test tests[] = {
      {"note_states_start_pending", test_note_states_start_pending},
      {"note_states_tap_hit_and_miss", test_note_states_tap_hit_and_miss},
      {"note_states_hold_head_hit", test_note_states_hold_head_hit},
      {"note_states_hold_tail_judged", test_note_states_hold_tail_judged},
      {"note_states_hold_missed_keeps_tail_until_its_time_is_over",
       test_note_states_hold_missed_keeps_tail_until_its_time_is_over},
      {"note_states_held_tail_stays_while_held", test_note_states_held_tail_stays_while_held},
      {"note_states_carry_nothing_between_calls", test_note_states_carry_nothing_between_calls},
      {"note_states_ignore_judgements_outside_the_chart",
       test_note_states_ignore_judgements_outside_the_chart},
      {"playfield_lanes_are_flat", test_playfield_lanes_are_flat},
      {"playfield_gap_belongs_to_the_nearer_lane", test_playfield_gap_belongs_to_the_nearer_lane},
      {"playfield_slide_needs_to_pass_the_edge", test_playfield_slide_needs_to_pass_the_edge},
      {"polygon_triangles_are_clockwise", test_polygon_triangles_are_clockwise},
      {"line_quad_endpoints", test_line_quad_endpoints},
      {"cut_block_corners", test_cut_block_corners},
      {"road_perspective", test_road_perspective},
      {"measure_does_not_scale_chinese_twice", test_measure_does_not_scale_chinese_twice},
      {"measure_spacing_adds_one_gap_per_glyph", test_measure_spacing_adds_one_gap_per_glyph},
      {"spectrum_finds_the_band_of_a_tone", test_spectrum_finds_the_band_of_a_tone},
      {"spectrum_bands_hold_one_tone_each", test_spectrum_bands_hold_one_tone_each},
      {"spectrum_falls_when_the_music_stops", test_spectrum_falls_when_the_music_stops},
      {"key_sound_every_press_sounds", test_key_sound_every_press_sounds},
      {"key_sound_ignores_a_bounce", test_key_sound_ignores_a_bounce},
      {"key_sound_chord_is_thicker_not_louder", test_key_sound_chord_is_thicker_not_louder},
      {"key_sound_cuts_its_own_tail", test_key_sound_cuts_its_own_tail},
      {"key_sound_lanes_have_their_own_pitch", test_key_sound_lanes_have_their_own_pitch},
      {"key_sound_is_loud_but_never_clips", test_key_sound_is_loud_but_never_clips},
      {"melody_follows_the_music", test_melody_follows_the_music},
      {"key_sound_follows_the_tone", test_key_sound_follows_the_tone},
      {"key_sound_changes_its_style", test_key_sound_changes_its_style},
      {"key_sound_plays_a_piece_of_the_music", test_key_sound_plays_a_piece_of_the_music},
  };
  for (const Test& test : tests) {
    const int before = g_failures;
    test.run();
    std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", test.name);
  }
  std::printf("%d checks, %d failures\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
