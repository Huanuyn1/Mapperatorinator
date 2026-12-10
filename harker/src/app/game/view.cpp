#include "app/game/view.hpp"

#include "app/game/road.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "app/playfield_layout.hpp"
#include "app/ui/fracture.hpp"
#include "app/ui/shapes.hpp"
#include "app/ui/term.hpp"
#include "app/ui/widgets.hpp"
#include "app/view_text.hpp"

namespace harker::app {
namespace {

// How many of the latest judgements the picture looks at. Chords and streams
// put several inside one flash, and the list is in the order they were
// judged, which is not quite the order they were hit in.
constexpr std::size_t kJudgementLookback = 16;

// The moment a note that was not hit is given up: the judge's good window
// and the grace on top of it, as the program sets them.
constexpr SongTime kMissAfter = 300'000;  // good window + input grace

// How long each part of a hit lasts, in song time.
constexpr SongTime kImpact = 33'000;        // the solid block on the line: two frames
constexpr SongTime kBandFlash = 120'000;    // the band under the line goes back
constexpr SongTime kBeam = 150'000;         // the light up the lane dies away
constexpr SongTime kComboPunch = 80'000;    // the combo number is knocked, and comes back
constexpr SongTime kWord = 450'000;         // how long the word of a judgement stays

// How wide the road is at its far end, as a share of its width at the
// judgement line.
constexpr float kFarScale = 0.68f;
// How often a rung crosses the road, in seconds of song time.
constexpr float kRungSeconds = 0.25f;
// The two panels beside the road.
constexpr float kPanelWidth = 196.0f;
constexpr float kPanelLeft = 28.0f;
constexpr float kPanelRight = 1056.0f;
constexpr float kPanelTop = 34.0f;

SDL_Color grade_color(const Theme::Color& c, Grade grade) {
  switch (grade) {
    case Grade::Perfect: return c.grade_perfect;
    case Grade::Great: return c.grade_great;
    case Grade::Good: return c.grade_good;
    case Grade::Miss: return c.grade_miss;
  }
  return c.grade_good;
}

// A colour moved towards `other` by `amount`, 0 to 1.
SDL_Color towards(SDL_Color color, SDL_Color other, float amount) {
  const auto channel = [amount](Uint8 from, Uint8 to) {
    return static_cast<Uint8>(from + (static_cast<float>(to) - from) * amount);
  };
  return SDL_Color{channel(color.r, other.r), channel(color.g, other.g), channel(color.b, other.b),
                   color.a};
}

// The same colour with its alpha set, `alpha` from 0 to 1.
SDL_Color with_alpha(SDL_Color color, float alpha) {
  color.a = static_cast<Uint8>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
  return color;
}

// The moment a judgement happened, in song time: the note's time plus how
// far off the hit was. A miss carries no time of its own; it is given up a
// fixed while after the note.
SongTime judged_at(const Note& note, const Judgement& j) {
  if (j.grade == Grade::Miss) return (j.tail ? note.end_time : note.time) + kMissAfter;
  return (j.tail ? note.end_time : note.time) + j.delta;
}

// What the latest judgements say: the newest one of each lane, and when the
// two newest hits of all were.
struct Hits {
  std::vector<SongTime> age;  // per lane: how long ago its newest judgement was, or -1
  std::vector<Grade> grade;
  SongTime newest_hit = -1;
  SongTime before_that = -1;
};

Hits latest_hits(const Chart& chart, const std::vector<Judgement>& results, SongTime song_now,
                 int lanes) {
  Hits hits;
  hits.age.assign(static_cast<std::size_t>(lanes), -1);
  hits.grade.assign(static_cast<std::size_t>(lanes), Grade::Miss);
  int hits_seen = 0;
  for (std::size_t back = 0; back < results.size() && back < kJudgementLookback; ++back) {
    const Judgement& j = results[results.size() - 1 - back];
    if (j.note >= chart.notes.size()) continue;
    const Note& note = chart.notes[j.note];
    if (note.lane < 0 || note.lane >= lanes) continue;
    const SongTime at = judged_at(note, j);
    const SongTime age = song_now - at;
    if (age < 0) continue;
    if (j.grade != Grade::Miss) {
      if (hits_seen == 0) hits.newest_hit = at;
      if (hits_seen == 1) hits.before_that = at;
      ++hits_seen;
    }
    const std::size_t lane = static_cast<std::size_t>(note.lane);
    if (hits.age[lane] < 0 || age < hits.age[lane]) {
      hits.age[lane] = age;
      hits.grade[lane] = j.grade;
    }
  }
  return hits;
}

void flush(Paint& paint, const std::vector<SDL_Vertex>& shapes) {
  paint.geometry(shapes.data(), static_cast<int>(shapes.size()));
}

// The outline of a rectangle, `thickness` thick.
void outline(std::vector<SDL_Vertex>& out, float x, float y, float w, float h, float thickness,
             SDL_Color color) {
  ui::rect(out, x, y, w, thickness, color);
  ui::rect(out, x, y + h - thickness, w, thickness, color);
  ui::rect(out, x, y, thickness, h, color);
  ui::rect(out, x + w - thickness, y, thickness, h, color);
}

// A panel beside the road: a dark block, a 2px frame, and a short accent
// line at its top left corner.
void panel(std::vector<SDL_Vertex>& out, const Theme::Color::Term& tc, float x, float y, float w,
           float h) {
  ui::rect(out, x, y, w, h, with_alpha(tc.surface, 0.9f));
  outline(out, x, y, w, h, 2.0f, tc.border);
  ui::rect(out, x - 2.0f, y - 2.0f, 56.0f, 2.0f, tc.amber);
}

// How much of the pixel at (px, py) is inside the rounded rectangle `w` by
// `h` with corner radius `r`: 1 fully inside, 0 fully outside, and a one
// pixel fade at the edges. This is the anti-aliasing the baked note face gets.
float rounded_rect_coverage(float px, float py, float w, float h, float r) {
  const float cx = std::clamp(px, r, w - r);
  const float cy = std::clamp(py, r, h - r);
  const float dx = px - cx;
  const float dy = py - cy;
  const float dist = std::sqrt(dx * dx + dy * dy) - r;
  return std::clamp(0.5f - dist, 0.0f, 1.0f);
}

// One note as a textured quad cut from the atlas: lane `lane`'s block, tinted
// by `tint` so the same atlas serves every lane, the far ones dimmed and the
// missed ones grey.
void append_note_sprite(std::vector<SDL_Vertex>& out, int lane, float x0, float top, float w,
                        float h, SDL_FColor tint) {
  const float u0 = static_cast<float>(lane) / static_cast<float>(kGameLanes);
  const float u1 = static_cast<float>(lane + 1) / static_cast<float>(kGameLanes);
  const SDL_Vertex quad[6] = {
      {{x0, top}, tint, {u0, 0.0f}},           {{x0 + w, top}, tint, {u1, 0.0f}},
      {{x0 + w, top + h}, tint, {u1, 1.0f}},   {{x0, top}, tint, {u0, 0.0f}},
      {{x0 + w, top + h}, tint, {u1, 1.0f}},   {{x0, top + h}, tint, {u0, 1.0f}},
  };
  out.insert(out.end(), quad, quad + 6);
}

// A receptor as one textured quad cut from the whole receptor texture, tinted
// the lane's colour.
void append_receptor(std::vector<SDL_Vertex>& out, float x0, float top, float w, float h,
                     SDL_Color color) {
  const SDL_FColor tint = {static_cast<float>(color.r) / 255.0f,
                           static_cast<float>(color.g) / 255.0f,
                           static_cast<float>(color.b) / 255.0f, 1.0f};
  const SDL_Vertex quad[6] = {
      {{x0, top}, tint, {0.0f, 0.0f}},       {{x0 + w, top}, tint, {1.0f, 0.0f}},
      {{x0 + w, top + h}, tint, {1.0f, 1.0f}}, {{x0, top}, tint, {0.0f, 0.0f}},
      {{x0 + w, top + h}, tint, {1.0f, 1.0f}}, {{x0, top + h}, tint, {0.0f, 1.0f}},
  };
  out.insert(out.end(), quad, quad + 6);
}

}  // namespace

View::~View() {
  if (note_atlas_ != nullptr) SDL_DestroyTexture(note_atlas_);
  if (judge_tex_ != nullptr) SDL_DestroyTexture(judge_tex_);
  if (receptor_tex_ != nullptr) SDL_DestroyTexture(receptor_tex_);
}

void View::ensure_skin(Paint& paint, const Theme::Color& c, const Theme::Color::Term& tc) {
  if (note_atlas_ != nullptr) return;
  // Four blocks side by side, one per lane: a rounded face whose top edge is
  // lit and fades into the body, which darkens towards its front, all
  // anti-aliased on every edge. Baked once, so a note is one textured quad.
  constexpr int kBlock = 64;
  constexpr int kHeight = 32;
  constexpr int kRadius = 8;
  SDL_Surface* surface = SDL_CreateSurface(kBlock * kGameLanes, kHeight, SDL_PIXELFORMAT_RGBA32);
  if (surface == nullptr) return;
  for (int lane = 0; lane < kGameLanes; ++lane) {
    const int bx = lane * kBlock;
    const SDL_Color base = c.lane[static_cast<std::size_t>(lane)];
    const SDL_Color lit = towards(base, tc.white, 0.85f);
    const SDL_Color dark = towards(base, tc.background, 0.55f);
    for (int y = 0; y < kHeight; ++y) {
      for (int x = 0; x < kBlock; ++x) {
        const float coverage =
            rounded_rect_coverage(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f,
                                  static_cast<float>(kBlock), static_cast<float>(kHeight),
                                  static_cast<float>(kRadius));
        if (coverage <= 0.0f) {
          SDL_WriteSurfacePixel(surface, bx + x, y, 0, 0, 0, 0);
          continue;
        }
        // The top fifth fades from the lit edge into the body; the bottom two
        // fifths fade the body into the darker front.
        const float t = static_cast<float>(y) / static_cast<float>(kHeight - 1);
        SDL_Color color;
        if (t < 0.18f) {
          color = towards(lit, base, t / 0.18f);
        } else if (t < 0.62f) {
          color = base;
        } else {
          color = towards(base, dark, (t - 0.62f) / 0.38f);
        }
        SDL_WriteSurfacePixel(surface, bx + x, y, color.r, color.g, color.b,
                              static_cast<Uint8>(255.0f * coverage));
      }
    }
  }
  note_atlas_ = SDL_CreateTextureFromSurface(paint.renderer(), surface);
  SDL_DestroySurface(surface);
  if (note_atlas_ != nullptr) {
    SDL_SetTextureScaleMode(note_atlas_, SDL_SCALEMODE_LINEAR);  // perspective keeps it smooth
  }

  // The judgement line's glow: a horizontal bar that is brightest along the
  // middle and fades out top and bottom, so the line reads as lit rather than
  // as a hard 1px edge.
  {
    constexpr int kLineW = 128;
    constexpr int kLineH = 16;
    SDL_Surface* line = SDL_CreateSurface(kLineW, kLineH, SDL_PIXELFORMAT_RGBA32);
    if (line != nullptr) {
      for (int y = 0; y < kLineH; ++y) {
        const float dy = std::fabs(static_cast<float>(y) - static_cast<float>(kLineH - 1) * 0.5f) /
                         (static_cast<float>(kLineH - 1) * 0.5f);
        const float glow = 1.0f - std::clamp(dy, 0.0f, 1.0f);
        const Uint8 alpha = static_cast<Uint8>(255.0f * glow * glow);
        for (int x = 0; x < kLineW; ++x) {
          SDL_WriteSurfacePixel(line, x, y, 255, 255, 255, alpha);
        }
      }
      judge_tex_ = SDL_CreateTextureFromSurface(paint.renderer(), line);
      SDL_DestroySurface(line);
      if (judge_tex_ != nullptr) SDL_SetTextureScaleMode(judge_tex_, SDL_SCALEMODE_LINEAR);
    }
  }

  // The receptor: a white rounded frame, anti-aliased, tinted per lane when it
  // is drawn. It is the outline of where a note lands.
  {
    constexpr int kRecW = 64;
    constexpr int kRecH = 32;
    constexpr int kRecR = 8;
    constexpr int kRecBorder = 3;
    SDL_Surface* rec = SDL_CreateSurface(kRecW, kRecH, SDL_PIXELFORMAT_RGBA32);
    if (rec != nullptr) {
      for (int y = 0; y < kRecH; ++y) {
        for (int x = 0; x < kRecW; ++x) {
          const float outer = rounded_rect_coverage(static_cast<float>(x) + 0.5f,
                                                    static_cast<float>(y) + 0.5f,
                                                    static_cast<float>(kRecW),
                                                    static_cast<float>(kRecH), static_cast<float>(kRecR));
          const float inner = rounded_rect_coverage(
              static_cast<float>(x) + 0.5f - kRecBorder, static_cast<float>(y) + 0.5f - kRecBorder,
              static_cast<float>(kRecW - 2 * kRecBorder), static_cast<float>(kRecH - 2 * kRecBorder),
              static_cast<float>(std::max(kRecR - kRecBorder, 1)));
          const float border = std::clamp(outer - inner, 0.0f, 1.0f);
          SDL_WriteSurfacePixel(rec, x, y, 255, 255, 255, static_cast<Uint8>(255.0f * border));
        }
      }
      receptor_tex_ = SDL_CreateTextureFromSurface(paint.renderer(), rec);
      SDL_DestroySurface(rec);
      if (receptor_tex_ != nullptr) SDL_SetTextureScaleMode(receptor_tex_, SDL_SCALEMODE_LINEAR);
    }
  }
}

void View::set_settings(const ViewSettings& settings) { settings_ = settings; }

void View::set_state(const ViewState* state) { state_ = state; }

void View::start_countdown(std::int64_t end_ns) {
  counting_ = true;
  countdown_end_ns_ = end_ns;
}

void View::stop_countdown() { counting_ = false; }

void View::draw(Frame& frame) {
  Paint& paint = frame.paint;
  const Theme::Color& c = frame.theme.color;
  const Theme::Color::Term& tc = c.term;
  const Theme::Layout::Game& g = frame.theme.layout.game;
  const float width = static_cast<float>(frame.width);
  const float height = static_cast<float>(frame.height);

  // The frame rate, smoothed so it does not flicker.
  if (last_frame_ns_ != 0 && state_ != nullptr && state_->host_now_ns > last_frame_ns_) {
    const float instant =
        1'000'000'000.0f / static_cast<float>(state_->host_now_ns - last_frame_ns_);
    fps_ = fps_ == 0.0f ? instant : fps_ * 0.9f + instant * 0.1f;
  }
  if (state_ != nullptr) last_frame_ns_ = state_->host_now_ns;

  // Clear first: the judgement word, the offset and the countdown are drawn
  // with alpha, and without an opaque clear each frame they would pile up on
  // top of the previous frame's pixels once their moment has passed.
  paint.clear(tc.background);
  // The backdrop picture (a starfield); when it is missing, a gradient from
  // deep violet to the screen's own colour.
  if (SDL_Texture* picture = frame.resources.background()) {
    paint.texture(picture, SDL_FRect{0.0f, 0.0f, width, height});
  } else {
    std::vector<SDL_Vertex> bg;
    bg.reserve(6);
    Paint::append_fade(bg, SDL_FRect{0.0f, 0.0f, width, height}, tc.bg_top, tc.bg_bottom);
    paint.geometry(bg.data(), static_cast<int>(bg.size()));
  }
  if (SDL_Texture* bg = backdrop_.texture(paint, frame.resources.mono(), tc, 182, 51, 1.0f,
                                          static_cast<int>(width), static_cast<int>(height))) {
    paint.texture(bg, SDL_FRect{0.0f, 0.0f, width, height});
  }
  if (state_ == nullptr) return;
  const ViewState& state = *state_;
  if (state.chart == nullptr || state.score == nullptr || state.results == nullptr) return;
  const Chart& chart = *state.chart;
  // What is known about every note, worked out again from the judgements.
  // Nothing about it is kept between frames.
  compute_note_states(chart, *state.results, state.song_now, &note_states_);

  const int lanes = std::max(chart.lanes, 1);
  // The layout the input code maps a touch with: flat columns, full size at
  // the judgement line and below it.
  const platform::Playfield field = make_playfield(g, frame.width, lanes);
  // How fast the notes come, in road units per second. The speed only moves
  // the picture; the judgement uses time, not position.
  const float speed = g.pixels_per_second * std::max(settings_.scroll_speed, 0.05f);
  const float ahead = static_cast<float>(g.draw_ahead) / 1'000'000.0f * speed;
  const float half = g.note_height / 2.0f;
  // Above the line the road narrows towards the horizon.
  const game::Road road = game::Road::make(width, g.field_top, g.judge_y, kFarScale, ahead);
  const auto depth_of = [&](SongTime time) {
    return static_cast<float>(time - state.song_now) / 1'000'000.0f * speed;
  };
  const Hits hits = latest_hits(chart, *state.results, state.song_now, lanes);
  const auto lane_color = [&](int lane) {
    return c.lane[static_cast<std::size_t>(lane) % c.lane.size()];
  };
  const SongTime newest_age = hits.newest_hit >= 0 ? state.song_now - hits.newest_hit : -1;

  // The road: lanes of glass, lighter towards the player; the band under the
  // judgement line where the thumbs rest; the rungs that come down with the
  // notes; the edges of the lanes.
  {
    std::vector<SDL_Vertex> shapes;
    shapes.reserve(768);
    const float far_y = road.y_of(ahead);
    for (int lane = 0; lane < lanes; ++lane) {
      const float x0 = field.lane_x(lane);
      const float x1 = x0 + g.lane_width;
      Paint::append_quad(shapes, geometry::Vec2{road.x_of(x0, ahead), far_y},
                         geometry::Vec2{road.x_of(x1, ahead), far_y}, geometry::Vec2{x1, g.judge_y},
                         geometry::Vec2{x0, g.judge_y}, with_alpha(tc.dim, 0.06f),
                         with_alpha(tc.text, 0.14f));
      Paint::append_quad(shapes, geometry::Vec2{x0, g.judge_y}, geometry::Vec2{x1, g.judge_y},
                         geometry::Vec2{x1, height}, geometry::Vec2{x0, height},
                         with_alpha(tc.text, 0.20f), with_alpha(tc.text, 0.05f));
      // A judgement flashes the band in its colour: there at once, gone in
      // a straight line.
      const SongTime age = hits.age[static_cast<std::size_t>(lane)];
      if (age >= 0 && age < kBandFlash) {
        const float left = 1.0f - static_cast<float>(age) / static_cast<float>(kBandFlash);
        ui::rect(shapes, x0, g.judge_y, g.lane_width, height - g.judge_y,
                 with_alpha(grade_color(c, hits.grade[static_cast<std::size_t>(lane)]),
                            0.6f * left));
      }
    }
    // The rungs: one every quarter of a second of song time, thicker and
    // brighter the nearer they are.
    const float phase =
        static_cast<float>(state.song_now % static_cast<SongTime>(kRungSeconds * 1'000'000.0f)) /
        1'000'000.0f;
    for (int k = 0; k < 96; ++k) {
      const float depth = (static_cast<float>(k) * kRungSeconds - phase) * speed;
      if (depth > ahead) break;
      if (depth < 0.0f) continue;
      const float s = road.scale_at(depth);
      const float y = road.y_of(depth);
      for (int lane = 0; lane < lanes; ++lane) {
        const float x0 = field.lane_x(lane);
        Paint::append_line(shapes, geometry::Vec2{road.x_of(x0, depth), y},
                           geometry::Vec2{road.x_of(x0 + g.lane_width, depth), y},
                           1.5f + 3.5f * s, with_alpha(tc.dim, 0.14f + 0.42f * s));
      }
    }
    // The edges of the lanes: 3px, brighter towards the player, with a soft
    // edge. The far end is closed by a thinner line.
    for (int lane = 0; lane < lanes; ++lane) {
      const float x0 = field.lane_x(lane);
      for (const float x : {x0, x0 + g.lane_width}) {
        const geometry::Vec2 far{road.x_of(x, ahead), far_y};
        const geometry::Vec2 near{x, g.judge_y};
        for (const float spread : {5.0f, 1.5f}) {
          Paint::append_quad(shapes, geometry::Vec2{far.x - spread, far.y},
                             geometry::Vec2{far.x + spread, far.y},
                             geometry::Vec2{near.x + spread, near.y},
                             geometry::Vec2{near.x - spread, near.y},
                             with_alpha(tc.dim, spread > 2.0f ? 0.04f : 0.3f),
                             with_alpha(tc.white, spread > 2.0f ? 0.14f : 1.0f));
        }
      }
    }
    Paint::append_line(shapes, geometry::Vec2{road.x_of(field.field_x(), ahead), far_y},
                       geometry::Vec2{road.x_of(field.field_x() + field.field_width(), ahead), far_y},
                       2.0f, with_alpha(tc.dim, 0.5f));
    flush(paint, shapes);
  }

  // A hit lights its lane: a column from the line up the road, in the
  // colour of the lane, gone in a tenth of a second.
  {
    std::vector<SDL_Vertex> lights;
    lights.reserve(64);
    for (int lane = 0; lane < lanes; ++lane) {
      const SongTime age = hits.age[static_cast<std::size_t>(lane)];
      if (age < 0 || age >= kBeam) continue;
      const float left = 1.0f - static_cast<float>(age) / static_cast<float>(kBeam);
      const float x0 = field.lane_x(lane);
      const float x1 = x0 + g.lane_width;
      const float reach = 280.0f;
      Paint::append_quad(lights, geometry::Vec2{road.x_of(x0, reach), road.y_of(reach)},
                         geometry::Vec2{road.x_of(x1, reach), road.y_of(reach)},
                         geometry::Vec2{x1, g.judge_y}, geometry::Vec2{x0, g.judge_y},
                         with_alpha(lane_color(lane), 0.0f),
                         with_alpha(lane_color(lane), 0.34f * left));
    }
    flush(paint, lights);
  }

  // The notes are baked faces cut from one atlas: a lit top edge, the body
  // and a darker front, tinted per lane and dimmed with distance. A hold is
  // the same head plus a translucent column. A missed note keeps falling, in
  // grey.
  if (!settings_.hide_notes) {
    ensure_skin(paint, c, tc);
    std::vector<SDL_Vertex> heads;
    std::vector<SDL_Vertex> holds;
    heads.reserve(512);
    holds.reserve(128);
    const auto draw_note = [&](const Note& note, NoteState note_state, bool tail_on_the_way) {
      const int lane = note.lane;
      if (lane < 0 || lane >= lanes) return;
      const float raw = depth_of(note.time);
      const bool held = note_state == NoteState::Holding;
      const bool dead = note_state == NoteState::Missed;
      // Past the line a note that has not been hit creeps down at a quarter
      // speed, so it stays visible until it is actually given up as a miss
      // instead of falling off the screen first.
      const float depth =
          held ? 0.0f : (raw >= 0.0f ? raw : std::max(raw * 0.25f, -0.6f * road.camera));
      const float tail_depth =
          note.is_hold() ? std::max(depth_of(note.end_time), -0.6f * road.camera) : depth;
      // Not on the road yet, or gone below the picture. A hold whose head is
      // gone still has its tail on the way.
      if (raw > ahead) return;
      const bool head_gone = !held && road.y_of(depth) - half > height;
      if (head_gone && !(note.is_hold() && tail_on_the_way)) return;
      const SDL_Color base = dead ? tc.dim : lane_color(lane);
      if (note.is_hold()) {
        const float from = std::min(tail_depth, ahead);
        const float to = held ? 0.0f : depth;
        if (to > from) {
          const float x0 = field.lane_x(lane) + g.hold_inset;
          const float x1 = field.lane_x(lane) + g.lane_width - g.hold_inset;
          // The body is solid enough to read as "hold this": a bar that must
          // be kept pressed, not a tap.
          Paint::append_quad(holds, geometry::Vec2{road.x_of(x0, from), road.y_of(from)},
                             geometry::Vec2{road.x_of(x1, from), road.y_of(from)},
                             geometry::Vec2{road.x_of(x1, to), road.y_of(to)},
                             geometry::Vec2{road.x_of(x0, to), road.y_of(to)},
                             with_alpha(base, 0.55f), with_alpha(base, 0.95f));
        }
      }
      if (head_gone) return;
      const float s = road.scale_at(depth);
      const float y = road.y_of(depth);
      const float h = g.note_height * s;
      const float x0 = road.x_of(field.lane_x(lane) + g.note_inset, depth);
      const float w = (g.lane_width - 2.0f * g.note_inset) * s;
      const float top = y - h / 2.0f;
      // The tint dims the face with distance and greys a miss; the atlas
      // itself carries the lane's colour.
      const float dim = 1.0f - (1.0f - std::min(s, 1.0f)) * 0.4f;
      const SDL_FColor tint = dead ? SDL_FColor{0.42f, 0.48f, 0.58f, 1.0f}
                                   : SDL_FColor{dim, dim, dim, 1.0f};
      append_note_sprite(heads, lane, x0, top, w, h, tint);
      // A hold wears a bright cap on its head: it is not a tap, it has to be
      // kept pressed. Without it the head reads like an ordinary note and the
      // player taps it, which misses the hold.
      if (note.is_hold()) {
        ui::rect(holds, x0, top, w, std::max(1.5f, h * 0.16f), tc.white);
      }
    };

    // The notes still to be judged, from the ones near the line to the far
    // end of the road.
    auto it = std::lower_bound(chart.notes.begin(), chart.notes.end(), state.song_now - 300'000,
                               [](const Note& note, SongTime t) { return note.time < t; });
    for (; it != chart.notes.end(); ++it) {
      if (depth_of(it->time) > ahead) break;
      const std::size_t index = static_cast<std::size_t>(it - chart.notes.begin());
      if (note_states_.state[index] != NoteState::Pending) continue;
      draw_note(*it, NoteState::Pending, false);
    }
    // The holds whose tail is still on its way. Their heads can be long gone,
    // so they are not in the range above.
    for (std::size_t index = 0; index < chart.notes.size(); ++index) {
      if (note_states_.tail_on_the_way[index]) {
        draw_note(chart.notes[index], note_states_.state[index], true);
      }
    }
    // All the heads in one textured batch; the hold columns in one flat one.
    if (note_atlas_ != nullptr) {
      paint.geometry(note_atlas_, heads.data(), static_cast<int>(heads.size()));
    }
    flush(paint, holds);
  }

  // The judgement line and, on each lane, the receptor — the outline of where
  // a note lands. Both are baked textures: the line glows and the frame is
  // rounded instead of being hard-edged geometry.
  {
    if (judge_tex_ != nullptr) {
      paint.texture(judge_tex_, SDL_FRect{static_cast<float>(field.field_x()), g.judge_y - 8.0f,
                                          static_cast<float>(field.field_width()), 16.0f});
    }
    std::vector<SDL_Vertex> receptors;
    receptors.reserve(24);
    // The receptor is taller than the note and centred on the judgement line,
    // so the landing spot reads clearly and grows evenly up and down.
    const float receptor_h = g.note_height * 2.0f;
    for (int lane = 0; lane < lanes; ++lane) {
      const float x0 = field.lane_x(lane) + g.note_inset;
      const float w = g.lane_width - 2.0f * g.note_inset;
      append_receptor(receptors, x0, g.judge_y - receptor_h / 2.0f, w, receptor_h, lane_color(lane));
    }
    if (receptor_tex_ != nullptr) {
      paint.geometry(receptor_tex_, receptors.data(), static_cast<int>(receptors.size()));
    }
  }

  // The hit itself: two frames of a white block across the whole lane. The
  // note-shatter effect is off for now — it rebuilt and re-triangulated the
  // pieces every frame, and turned out to be a measurable source of frame
  // drops.
  {
    std::vector<SDL_Vertex> effects;
    effects.reserve(64);
    for (int lane = 0; lane < lanes; ++lane) {
      const SongTime age = hits.age[static_cast<std::size_t>(lane)];
      if (age < 0 || age >= kImpact) continue;
      const float x = field.lane_x(lane);
      ui::rect(effects, x, g.judge_y - half * 1.4f, g.lane_width, g.note_height * 1.4f, tc.white);
    }
    flush(paint, effects);
  }

  // The frame of the screen: 2px, with heavier corners. It stays still — the
  // whole-screen flash on a hit was distracting.
  {
    std::vector<SDL_Vertex> edge;
    edge.reserve(64);
    outline(edge, 6.0f, 14.0f, width - 12.0f, height - 20.0f, 2.0f, tc.border);
    const float corner = 28.0f;
    for (const float x : {6.0f, width - 6.0f - corner}) {
      for (const float y : {14.0f, height - 6.0f - corner}) {
        const bool left = x < width / 2.0f;
        const bool top = y < height / 2.0f;
        ui::rect(edge, left ? x : x + corner - 4.0f, y, 4.0f, corner, tc.dim);
        ui::rect(edge, x, top ? y : y + corner - 4.0f, corner, 4.0f, tc.dim);
      }
    }
    flush(paint, edge);
  }

  // The progress of the song along the top edge: 6px, amber to mint.
  {
    std::vector<SDL_Vertex> bar;
    bar.reserve(32);
    const float progress =
        state.song_end > 0
            ? std::clamp(static_cast<float>(state.song_now) / static_cast<float>(state.song_end),
                         0.0f, 1.0f)
            : 0.0f;
    ui::rect(bar, 0.0f, 0.0f, width, 6.0f, with_alpha(tc.text, 0.12f));
    if (progress > 0.0f) {
      Paint::append_quad(bar, geometry::Vec2{0.0f, 6.0f}, geometry::Vec2{0.0f, 0.0f},
                         geometry::Vec2{width * progress, 0.0f},
                         geometry::Vec2{width * progress, 6.0f}, c.accent, c.accent_2);
    }
    flush(paint, bar);
  }

  // The two panels beside the road: the score and the counts on the left,
  // the song and the combo on the right.
  const Font& mono = frame.resources.mono();
  const Font& hud = frame.resources.hud();
  const Font& digits = frame.resources.combo();
  const Score& score = *state.score;
  // The words follow the language of the menu.
  const view_text::Strings& words =
      settings_.language == "chinese" ? view_text::kChinese : view_text::kEnglish;
  char text[200];
  {
    std::vector<SDL_Vertex> panels;
    panels.reserve(64);
    panel(panels, tc, kPanelLeft, kPanelTop, kPanelWidth, 196.0f);
    panel(panels, tc, kPanelRight, kPanelTop, kPanelWidth, 168.0f);
    flush(paint, panels);
  }
  const float lx = kPanelLeft + 18.0f;
  const float rx = kPanelRight + 18.0f;
  const float label_h = mono.height();
  mono.draw(paint, lx, kPanelTop + 16.0f, words.score, tc.dim);
  std::snprintf(text, sizeof(text), "%07d", score.points);
  hud.draw(paint, lx, kPanelTop + 34.0f, text, tc.white);
  const double seconds = std::max(static_cast<double>(state.song_now) / 1e6, 0.0);
  const double total = static_cast<double>(state.song_end) / 1e6;
  std::snprintf(text, sizeof(text), "%d:%02d / %d:%02d", static_cast<int>(seconds) / 60,
                static_cast<int>(seconds) % 60, static_cast<int>(total) / 60,
                static_cast<int>(total) % 60);
  mono.draw(paint, rx, kPanelTop + 40.0f, text, tc.cyan);
  const std::string title = chart.title.empty() ? std::string("harker") : chart.title;
  const float title_scale = std::min(1.0f, (kPanelWidth - 36.0f) / std::max(mono.measure(title), 1.0f));
  mono.draw(paint, rx, kPanelTop + 16.0f, title, tc.text, title_scale);
  // The combo, knocked by a hit: white for a moment, then amber.
  if (score.combo > 0) {
    const bool knocked = newest_age >= 0 && newest_age < kComboPunch;
    mono.draw(paint, rx, kPanelTop + 70.0f, words.combo, tc.dim);
    std::snprintf(text, sizeof(text), "%d", score.combo);
    const float scale = 0.44f;
    digits.draw(paint, rx - 4.0f, kPanelTop + 84.0f, text, knocked ? tc.white : tc.amber, scale);
  }
  // The four counts, each in the colour of its judgement.
  const char* const labels[4] = {words.perfect, words.great, words.good, words.miss};
  const int counts[4] = {score.perfect, score.great, score.good, score.miss};
  const SDL_Color count_colors[4] = {c.grade_perfect, c.grade_great, c.grade_good, c.grade_miss};
  float count_y = kPanelTop + 132.0f;
  for (int i = 0; i < 4; ++i) {
    mono.draw(paint, lx, count_y, labels[i], tc.dim);
    std::snprintf(text, sizeof(text), "%d", counts[i]);
    mono.draw(paint, lx + 78.0f, count_y, text, count_colors[i]);
    count_y += label_h + 4.0f;
  }

  // The latest judgement, as a word over the far end of the road, with how
  // far off the hit was under it. It is there, and then it is not.
  if (state.has_judgement && !state.results->empty()) {
    const Judgement& last = state.results->back();
    const SongTime age = state.song_now - judged_at(chart.notes[last.note], last);
    if (age >= 0 && age < kWord) {
      const char* name = words.miss;
      switch (last.grade) {
        case Grade::Perfect: name = words.perfect; break;
        case Grade::Great: name = words.great; break;
        case Grade::Good: name = words.good; break;
        case Grade::Miss: break;
      }
      const Font& word = frame.resources.judge();
      const float scale = 0.62f;
      word.draw(paint, width / 2.0f - word.measure(name, scale) / 2.0f, 30.0f, name,
                grade_color(c, last.grade), scale);
      if (last.grade != Grade::Miss && !last.tail) {
        std::snprintf(text, sizeof(text), "%+.1f ms", static_cast<double>(last.delta) / 1000.0);
        mono.draw(paint, width / 2.0f - mono.measure(text) / 2.0f, 30.0f + word.height() * scale + 4.0f,
                  text, tc.dim);
      }
    }
  }

  if (settings_.show_fps) {
    std::snprintf(text, sizeof(text), "fps  %5.1f", static_cast<double>(fps_));
    mono.draw(paint, width - 20.0f - mono.measure(text), height - 20.0f - label_h, text, tc.dim);
  }

  // The count to the start of the song: a big number over the empty road.
  if (counting_) {
    const std::int64_t left = countdown_end_ns_ - frame.now_ns;
    if (left > 0) {
      std::snprintf(text, sizeof(text), "%d", static_cast<int>((left + 999'999'999) / 1'000'000'000));
      digits.draw(paint, width / 2.0f - digits.measure(text) / 2.0f,
                  (g.field_top + g.judge_y) / 2.0f - digits.height() * 0.54f, text, tc.white);
    }
  }

  // What a developer wants to see, and a player does not.
  if (settings_.debug) {
    const float line_height = label_h + 4.0f;
    float y = height - 20.0f - label_h;
    const float at = 20.0f;
    // The calls of the frame before this line was drawn.
    std::snprintf(text, sizeof(text), "draws  %llu",
                  static_cast<unsigned long long>(paint.draw_calls()));
    mono.draw(paint, at, y, text, tc.dim);
    y -= line_height;
    if (state.clock != nullptr) {
      const ClockStats& stats = state.clock->stats();
      std::snprintf(text, sizeof(text), "clock  err %+5lld us   samples %u   snaps %u",
                    static_cast<long long>(stats.last_error), stats.samples, stats.snaps);
      mono.draw(paint, at, y, text, state.clock->locked() ? tc.dim : tc.amber);
      y -= line_height;
    }
    std::snprintf(text, sizeof(text), "audio  %s  %d Hz", state.audio_name, state.sample_rate);
    mono.draw(paint, at, y, text, tc.dim);
  }
}

}  // namespace harker::app
