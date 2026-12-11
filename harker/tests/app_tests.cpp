// Tests for the parts of the presentation layer that need neither SDL nor a
// window: what the picture knows about the notes, the geometry of the lanes,
// the shapes the picture is drawn with and the width of its text.
//
// These are the parts that used to have no tests at all, and they are the
// parts where a mistake shows up as "the game does not feel like I hit it".
#include <array>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <sstream>
#include <string>
#include <vector>

#include "app/font_metrics.hpp"
#include "app/game/road.hpp"
#include "app/game/spectrum.hpp"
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
  };
  for (const Test& test : tests) {
    const int before = g_failures;
    test.run();
    std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", test.name);
  }
  std::printf("%d checks, %d failures\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
