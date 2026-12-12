#include "app/game/view.hpp"

#include "app/game/road.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "app/playfield_layout.hpp"
#include "app/ui/shapes.hpp"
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
constexpr SongTime kFlash = 130'000;       // the burst of light on the key dies away
constexpr SongTime kPop = 120'000;         // the note that was hit swells and is gone
constexpr SongTime kKeySolid = 140'000;    // a key that was hit stays solid this long
constexpr SongTime kKeyFade = 140'000;     // and then fades back
constexpr SongTime kBeam = 220'000;        // the light up the lane dies away
constexpr SongTime kRing = 220'000;        // the ring around the key opens
constexpr SongTime kRingSlow = 340'000;    // a second, thinner ring follows it
constexpr SongTime kSparks = 380'000;      // the sparks fly and fade

// The key of a lane: a patch of the road around the judgement line. How far
// it reaches above and below the line follows the size of the notes, so that
// the judgement grows with the picture. These are shares of the note's
// height.
constexpr float kKeyAboveRatio = 1.15f;
constexpr float kKeyBelowRatio = 0.77f;
// The judgement line itself: its half thickness and the height of its glow,
// also shares of the note's height.
constexpr float kLineHalfRatio = 0.029f;
constexpr float kLineGlowRatio = 0.154f;
constexpr float kKeyInset = 8.0f;
constexpr SongTime kComboPunch = 80'000;   // the combo number is knocked, and comes back
constexpr SongTime kWord = 450'000;        // how long the word of a judgement stays

// How often a rung crosses the road, in seconds of song time.
constexpr float kRungSeconds = 0.25f;

constexpr float kPi = 3.14159265358979323846f;

SDL_Color grade_color(const Theme::Color::Vapor& v, Grade grade) {
  switch (grade) {
    case Grade::Perfect: return v.grade_perfect;
    case Grade::Great: return v.grade_great;
    case Grade::Good: return v.grade_good;
    case Grade::Miss: return v.grade_miss;
  }
  return v.grade_good;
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

// One corner of a flat shape.
SDL_Vertex vertex(float x, float y, SDL_Color color) {
  return SDL_Vertex{{x, y},
                    {static_cast<float>(color.r) / 255.0f, static_cast<float>(color.g) / 255.0f,
                     static_cast<float>(color.b) / 255.0f, static_cast<float>(color.a) / 255.0f},
                    {0.0f, 0.0f}};
}

// A number from 0 to 1 that is the same every time it is asked for the same
// `n`: where a spark flies, so that it flies the same way on every frame.
float scatter(std::uint32_t n) {
  std::uint32_t x = (n ^ 0x9e3779b9u) * 0x85ebca6bu;
  x ^= x >> 13;
  x *= 0xc2b2ae35u;
  x ^= x >> 16;
  return static_cast<float>(x) / 4294967296.0f;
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

// How far the pixel at (px, py) is outside the rounded rectangle `w` by `h`
// with corner radius `r`: negative inside it, positive outside.
float rounded_rect_edge(float px, float py, float w, float h, float r) {
  const float dx = std::fabs(px - w / 2.0f) - (w / 2.0f - r);
  const float dy = std::fabs(py - h / 2.0f) - (h / 2.0f - r);
  return std::sqrt(std::max(dx, 0.0f) * std::max(dx, 0.0f) + std::max(dy, 0.0f) * std::max(dy, 0.0f)) +
         std::min(std::max(dx, dy), 0.0f) - r;
}

// The four corners of a quad, as an outline of four lines.
void append_outline(std::vector<SDL_Vertex>& out, const geometry::Vec2* corners, float thickness,
                    SDL_Color color) {
  for (int i = 0; i < 4; ++i) {
    Paint::append_line(out, corners[i], corners[(i + 1) % 4], thickness, color);
  }
}

// A note on the road: its far edge and its near edge, each with its own
// width. A note lies on the road, so its far edge is further away: it is
// narrower, and it leans towards the vanishing point with the lanes.
struct NoteQuad {
  float far_x = 0.0f;
  float far_w = 0.0f;
  float far_y = 0.0f;
  float near_x = 0.0f;
  float near_w = 0.0f;
  float near_y = 0.0f;
};

// The same note with every edge moved out by `reach`: the glow around it.
NoteQuad expand_note(const NoteQuad& note, float reach) {
  NoteQuad out;
  out.far_x = note.far_x - reach;
  out.far_w = note.far_w + 2.0f * reach;
  out.far_y = note.far_y - reach;
  out.near_x = note.near_x - reach;
  out.near_w = note.near_w + 2.0f * reach;
  out.near_y = note.near_y + reach;
  return out;
}

// One note as a textured quad cut from the atlas: lane `lane`'s block, tinted
// by `tint` so the same atlas serves every lane, the far ones dimmed and the
// missed ones grey. The atlas has two rows: the face in the upper half
// (`v` from 0 to 0.5) and the soft halo in the lower one (0.5 to 1).
void append_note_sprite(std::vector<SDL_Vertex>& out, int lane, const NoteQuad& note,
                        SDL_FColor tint, bool halo) {
  const float u0 = static_cast<float>(lane) / static_cast<float>(kGameLanes);
  const float u1 = static_cast<float>(lane + 1) / static_cast<float>(kGameLanes);
  const float v0 = halo ? 0.5f : 0.0f;
  const float v1 = halo ? 1.0f : 0.5f;
  const SDL_Vertex quad[6] = {
      {{note.far_x, note.far_y}, tint, {u0, v0}},
      {{note.far_x + note.far_w, note.far_y}, tint, {u1, v0}},
      {{note.near_x + note.near_w, note.near_y}, tint, {u1, v1}},
      {{note.far_x, note.far_y}, tint, {u0, v0}},
      {{note.near_x + note.near_w, note.near_y}, tint, {u1, v1}},
      {{note.near_x, note.near_y}, tint, {u0, v1}},
  };
  out.insert(out.end(), quad, quad + 6);
}

// The same for a whole texture of its own, with a tint of its own: the burst
// of a hit.
void append_sprite(std::vector<SDL_Vertex>& out, float x0, float top, float w, float h,
                   SDL_FColor tint) {
  const SDL_Vertex quad[6] = {
      {{x0, top}, tint, {0.0f, 0.0f}},       {{x0 + w, top}, tint, {1.0f, 0.0f}},
      {{x0 + w, top + h}, tint, {1.0f, 1.0f}}, {{x0, top}, tint, {0.0f, 0.0f}},
      {{x0 + w, top + h}, tint, {1.0f, 1.0f}}, {{x0, top + h}, tint, {0.0f, 1.0f}},
  };
  out.insert(out.end(), quad, quad + 6);
}

SDL_FColor to_fcolor(SDL_Color color, float alpha) {
  return SDL_FColor{static_cast<float>(color.r) / 255.0f, static_cast<float>(color.g) / 255.0f,
                    static_cast<float>(color.b) / 255.0f, std::clamp(alpha, 0.0f, 1.0f)};
}

}  // namespace

View::~View() {
  for (SDL_Texture* texture : {note_atlas_, judge_tex_, burst_tex_, sun_tex_, vignette_tex_, scan_tex_}) {
    if (texture != nullptr) SDL_DestroyTexture(texture);
  }
}

void View::ensure_skin(Paint& paint, const Theme::Color::Vapor& v, const Theme::Layout::Game& g,
                       int canvas_height) {
  if (note_atlas_ != nullptr) return;

  // The notes: four columns side by one per lane, and two rows. Above, the
  // face: a solid block of the lane's colour, square corners, lit along its
  // top and shaded at its foot, with a rim of light on its edges. Below,
  // the halo: the colour of the lane, brightest under the face and gone at
  // the rim. Four times the size they are drawn at, so that the detail
  // survives the perspective; baked once, so a note is one textured quad.
  {
    constexpr int kCell = 256;
    constexpr int kFace = 84;
    constexpr float kRadius = 0.0f;
    constexpr float kRim = 18.0f;  // how far inside its cell the halo's face sits: the glow's reach
    SDL_Surface* surface = SDL_CreateSurface(kCell * kGameLanes, kFace * 2, SDL_PIXELFORMAT_RGBA32);
    if (surface != nullptr) {
      for (int lane = 0; lane < kGameLanes; ++lane) {
        const int bx = lane * kCell;
        const SDL_Color base = v.lane[static_cast<std::size_t>(lane)];
        // The body of a note is the lane's colour, half see-through, so that
        // the road shows through it. The light of the note is all in its
        // edges and in the glow around it.
        const SDL_Color lit = towards(base, v.text, 0.25f);
        const SDL_Color dark = towards(base, v.glass, 0.25f);
        // The edge is bright, but not white-hot: a note that glares is a
        // note the player stops looking at.
        const SDL_Color edge_color = towards(base, v.text, 0.6f);
        // The glow around the note is the lane's own colour, bright.
        const SDL_Color halo_color = towards(base, v.text, 0.45f);
        for (int y = 0; y < kFace; ++y) {
          for (int x = 0; x < kCell; ++x) {
            const float px = static_cast<float>(x) + 0.5f;
            const float py = static_cast<float>(y) + 0.5f;
            const float edge = rounded_rect_edge(px, py, kCell, kFace, kRadius);
            // The glow: a ring around the face, brightest on the face's edge
            // and gone by the border of the cell. Its middle is empty, so
            // that a translucent note shows the road through it instead of
            // a wash of white.
            const float shrunk =
                rounded_rect_edge(px - kRim, py - kRim, kCell - 2.0f * kRim, kFace - 2.0f * kRim, 0.0f);
            const float tight = std::clamp(1.0f - std::fabs(shrunk) / (kRim * 0.45f), 0.0f, 1.0f);
            const float wide = std::clamp(1.0f - std::fabs(shrunk) / (kRim * 1.7f), 0.0f, 1.0f);
            const float glow = tight * 0.6f + wide * wide * 0.3f;
            SDL_WriteSurfacePixel(surface, bx + x, kFace + y, halo_color.r, halo_color.g,
                                  halo_color.b, static_cast<Uint8>(255.0f * glow));
            const float coverage = std::clamp(0.5f - edge, 0.0f, 1.0f);
            if (coverage <= 0.0f) {
              SDL_WriteSurfacePixel(surface, bx + x, y, 0, 0, 0, 0);
              continue;
            }
            const float t = py / static_cast<float>(kFace);
            // The body: lit at the top, the lane's colour in the middle,
            // shaded at the foot.
            const SDL_Color body =
                t < 0.45f ? towards(lit, base, t / 0.45f) : towards(base, dark, (t - 0.45f) / 0.55f);
            // A rim of light on the edges, most of all along the top.
            const float rim = std::clamp(1.0f + edge / 4.0f, 0.0f, 1.0f);
            // The body is see-through and the edge is not: the edge is laid
            // over the body, so the road shows through the middle of a note
            // and not through its frame.
            const float body_alpha = coverage * (0.52f - 0.24f * t);
            const float edge_alpha = coverage * rim * (0.82f - 0.36f * t);
            const float total = edge_alpha + body_alpha * (1.0f - edge_alpha);
            if (total <= 0.0f) {
              SDL_WriteSurfacePixel(surface, bx + x, y, 0, 0, 0, 0);
              continue;
            }
            const float keep = body_alpha * (1.0f - edge_alpha);
            const SDL_Color color{
                static_cast<Uint8>((edge_color.r * edge_alpha + body.r * keep) / total),
                static_cast<Uint8>((edge_color.g * edge_alpha + body.g * keep) / total),
                static_cast<Uint8>((edge_color.b * edge_alpha + body.b * keep) / total),
                255};
            SDL_WriteSurfacePixel(surface, bx + x, y, color.r, color.g, color.b,
                                  static_cast<Uint8>(255.0f * total));
          }
        }
      }
      note_atlas_ = SDL_CreateTextureFromSurface(paint.renderer(), surface);
      SDL_DestroySurface(surface);
      if (note_atlas_ != nullptr) {
        SDL_SetTextureScaleMode(note_atlas_, SDL_SCALEMODE_LINEAR);  // perspective keeps it smooth
      }
    }
  }

  // The judgement line's glow: a horizontal bar that is brightest along the
  // middle and fades out top and bottom, so the line reads as lit rather than
  // as a hard edge.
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

  // The burst of a hit: a soft disc of light.
  {
    constexpr int kBurst = 64;
    constexpr float kMiddle = static_cast<float>(kBurst) / 2.0f;
    SDL_Surface* burst = SDL_CreateSurface(kBurst, kBurst, SDL_PIXELFORMAT_RGBA32);
    if (burst != nullptr) {
      for (int y = 0; y < kBurst; ++y) {
        for (int x = 0; x < kBurst; ++x) {
          const float r = std::hypot(static_cast<float>(x) + 0.5f - kMiddle, static_cast<float>(y) + 0.5f - kMiddle) / kMiddle;
          const float glow = std::clamp(1.0f - r, 0.0f, 1.0f);
          SDL_WriteSurfacePixel(burst, x, y, 255, 255, 255, static_cast<Uint8>(255.0f * glow * glow));
        }
      }
      burst_tex_ = SDL_CreateTextureFromSurface(paint.renderer(), burst);
      SDL_DestroySurface(burst);
      if (burst_tex_ != nullptr) SDL_SetTextureScaleMode(burst_tex_, SDL_SCALEMODE_LINEAR);
    }
  }

  // The sun: a disc that goes from pale amber to magenta, with stripes cut
  // out of its lower part, thicker the lower they are. It lies behind the
  // road, which dims it.
  {
    const int size = std::max(2, static_cast<int>(g.sun_radius * 2.0f));
    const float radius = static_cast<float>(size) / 2.0f;
    SDL_Surface* sun = SDL_CreateSurface(size, size, SDL_PIXELFORMAT_RGBA32);
    if (sun != nullptr) {
      // Where each stripe starts and how thick it is.
      std::vector<std::pair<float, float>> stripes;
      for (float y = radius * 0.62f, k = 0.0f; y < static_cast<float>(size) && k < 16.0f; k += 1.0f) {
        const float gap = 3.0f + 2.4f * k;
        stripes.emplace_back(y, y + gap);
        y += gap + 20.0f - 1.6f * k;
      }
      for (int y = 0; y < size; ++y) {
        const float py = static_cast<float>(y) + 0.5f;
        bool cut = false;
        for (const auto& stripe : stripes) {
          if (py >= stripe.first && py < stripe.second) cut = true;
        }
        for (int x = 0; x < size; ++x) {
          const float px = static_cast<float>(x) + 0.5f;
          const float coverage =
              std::clamp(0.5f - (std::hypot(px - radius, py - radius) - radius), 0.0f, 1.0f);
          if (cut || coverage <= 0.0f) {
            SDL_WriteSurfacePixel(sun, x, y, 0, 0, 0, 0);
            continue;
          }
          const float t = py / (2.0f * radius);
          const SDL_Color color = t < 0.5f ? towards(v.sun_top, v.sun_mid, t / 0.5f)
                                           : towards(v.sun_mid, v.sun_low, (t - 0.5f) / 0.5f);
          SDL_WriteSurfacePixel(sun, x, y, color.r, color.g, color.b,
                                static_cast<Uint8>(255.0f * coverage));
        }
      }
      sun_tex_ = SDL_CreateTextureFromSurface(paint.renderer(), sun);
      SDL_DestroySurface(sun);
      if (sun_tex_ != nullptr) SDL_SetTextureScaleMode(sun_tex_, SDL_SCALEMODE_LINEAR);
    }
  }

  // The vignette: clear in the middle, dark at the corners.
  {
    constexpr int kW = 320;
    constexpr int kH = 180;
    SDL_Surface* veil = SDL_CreateSurface(kW, kH, SDL_PIXELFORMAT_RGBA32);
    if (veil != nullptr) {
      for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
          const float r = std::hypot(static_cast<float>(x) + 0.5f - static_cast<float>(kW) / 2.0f,
                                     static_cast<float>(y) + 0.5f - static_cast<float>(kH) / 2.0f);
          const float t = std::clamp((r - 40.0f) / 150.0f, 0.0f, 1.0f);
          SDL_WriteSurfacePixel(veil, x, y, 5, 0, 20, static_cast<Uint8>(255.0f * 0.62f * t));
        }
      }
      vignette_tex_ = SDL_CreateTextureFromSurface(paint.renderer(), veil);
      SDL_DestroySurface(veil);
      if (vignette_tex_ != nullptr) SDL_SetTextureScaleMode(vignette_tex_, SDL_SCALEMODE_LINEAR);
    }
  }

  // The scanlines: every other row of the canvas a shade darker. One pixel
  // wide and as tall as the canvas, drawn at its own size.
  {
    const int rows = std::max(canvas_height, 2);
    SDL_Surface* lines = SDL_CreateSurface(2, rows, SDL_PIXELFORMAT_RGBA32);
    if (lines != nullptr) {
      for (int y = 0; y < rows; ++y) {
        const Uint8 alpha = y % 2 == 0 ? 18 : 0;
        SDL_WriteSurfacePixel(lines, 0, y, 0, 0, 0, alpha);
        SDL_WriteSurfacePixel(lines, 1, y, 0, 0, 0, alpha);
      }
      scan_tex_ = SDL_CreateTextureFromSurface(paint.renderer(), lines);
      SDL_DestroySurface(lines);
      if (scan_tex_ != nullptr) SDL_SetTextureScaleMode(scan_tex_, SDL_SCALEMODE_NEAREST);
    }
  }
}

void View::set_settings(const ViewSettings& settings) {
  settings_ = settings;
  level_ = std::clamp(settings.quality, 0, 2);
  frames_drawn_ = 0;
}

void View::set_state(const ViewState* state) { state_ = state; }

void View::start_countdown(std::int64_t end_ns) {
  counting_ = true;
  countdown_end_ns_ = end_ns;
}

void View::stop_countdown() { counting_ = false; }

void View::draw(Frame& frame) {
  Paint& paint = frame.paint;
  const Theme::Color::Vapor& v = frame.theme.color.vapor;
  const Theme::Layout::Game& g = frame.theme.layout.game;
  const float width = static_cast<float>(frame.width);
  const float height = static_cast<float>(frame.height);

  // The frame rate, smoothed so it does not flicker, and the time since the
  // last frame.
  float dt = 0.0f;
  if (state_ != nullptr && last_frame_ns_ != 0 && state_->host_now_ns > last_frame_ns_) {
    const float seconds = static_cast<float>(state_->host_now_ns - last_frame_ns_) / 1.0e9f;
    dt = std::min(seconds, 0.1f);
    const float instant = 1.0f / seconds;
    fps_ = fps_ == 0.0f ? instant : fps_ * 0.9f + instant * 0.1f;
  }
  if (state_ != nullptr) last_frame_ns_ = state_->host_now_ns;

  paint.clear(SDL_Color{0, 0, 0, 255});
  if (state_ == nullptr) return;
  const ViewState& state = *state_;
  if (state.chart == nullptr || state.score == nullptr || state.results == nullptr) return;
  const Chart& chart = *state.chart;
  // What is known about every note, worked out again from the judgements.
  // Nothing about it is kept between frames.
  compute_note_states(chart, *state.results, state.song_now, &note_states_);
  ensure_skin(paint, v, g, frame.height);

  // Another song, or the same one from its start: nothing of the old picture
  // is kept.
  if (state.music != last_music_ || state.song_now < last_song_now_ - 200'000) {
    visualizer_.clear();
    spectrum_.reset();
  }
  // The picture behind the road stands still while the song does, and has
  // no ink while there is no music.
  const bool song_moved = state.song_now != last_song_now_;
  last_music_ = state.music;
  last_song_now_ = state.song_now;

  // The picture behind the road is drawn at the level the settings ask for,
  // and less for good when the frame rate cannot keep up with it. The first
  // frames of a song are not counted: they say nothing about the frame rate.
  ++frames_drawn_;
  if (frames_drawn_ > 120) {
    if (fps_ > 0.0f && fps_ < 28.0f) {
      level_ = 0;
    } else if (fps_ > 0.0f && fps_ < 45.0f) {
      level_ = std::min(level_, 1);
    }
  }
  spectrum_.update(state.music, state.music_frames, state.sample_rate, state.song_now, dt);

  const float sun_x = width / 2.0f;
  const float sun_y = g.sun_y;

  // The road, worked out before the picture behind it: the rays of the
  // visualizer start at its edges.
  const int lanes = std::max(chart.lanes, 1);
  // The layout the input code maps a touch with: flat columns, full size at
  // the judgement line and below it.
  const platform::Playfield field = make_playfield(g, frame.width, lanes);
  // How fast the notes come, in road units per second. The speed only moves
  // the picture; the judgement uses time, not position.
  const float speed = g.pixels_per_second * std::max(settings_.scroll_speed, 0.05f);
  const float ahead = static_cast<float>(g.draw_ahead) / 1'000'000.0f * speed;
  // Above the line the road narrows towards the sun.
  const game::Road road = game::Road::make(width, g.field_top, g.judge_y, g.far_scale, ahead);
  const float far_y = road.y_of(ahead);
  // How far from the middle the road's edge is where the rays start.
  const float edge_near = field.field_x() + field.field_width();
  const float edge_far = road.x_of(edge_near, ahead);
  const float edge = edge_far + (edge_near - edge_far) * (g.rays_y - g.field_top) / (g.judge_y - g.field_top);
  const float spread = edge - width / 2.0f + 12.0f;

  // --- the world behind the road ---------------------------------------------
  // The road reaches the top of the picture, so there is usually no sky to
  // see: the floor is the whole background. A shorter road gets a dusk sky
  // above it.
  {
    auto& sky = batch_a_;
    sky.clear();
    const float h = g.field_top;
    if (h > 0.0f) {
      Paint::append_quad(sky, {0.0f, 0.0f}, {width, 0.0f}, {width, h * 0.45f}, {0.0f, h * 0.45f},
                         v.sky_top, v.sky_mid);
      Paint::append_quad(sky, {0.0f, h * 0.45f}, {width, h * 0.45f}, {width, h * 0.8f}, {0.0f, h * 0.8f},
                         v.sky_mid, v.sky_low);
      Paint::append_quad(sky, {0.0f, h * 0.8f}, {width, h * 0.8f}, {width, h}, {0.0f, h}, v.sky_low,
                         v.sky_horizon);
    }
    Paint::append_quad(sky, {0.0f, h}, {width, h}, {width, height}, {0.0f, height}, v.floor_far,
                       v.floor_near);
    flush(paint, sky);
  }
  // What the music looks like, as light over the sky.
  visualizer_.draw(paint, v, spectrum_, state.music != nullptr && song_moved ? dt : 0.0f,
                   state.music != nullptr ? 1.0f : 0.0f, level_, sun_x, sun_y, spread, frame.width,
                   frame.height);
  // The sun, behind the far end of the road, with a halo that breathes with
  // the bass.
  {
    auto& halo = batch_a_;
    halo.clear();
    Paint::append_glow(halo, {sun_x, sun_y}, g.sun_radius * 1.8f,
                       with_alpha(v.halo, 0.16f + 0.22f * spectrum_.bass()));
    paint.set_blend(Paint::Blend::Add);
    flush(paint, halo);
    paint.set_blend(Paint::Blend::Alpha);
  }
  if (sun_tex_ != nullptr) {
    paint.texture(sun_tex_, SDL_FRect{sun_x - g.sun_radius, sun_y - g.sun_radius,
                                      g.sun_radius * 2.0f, g.sun_radius * 2.0f});
  }
  // The grid on the floor: lines across it that come closer with the beat,
  // and lines along it that all run from the sun.
  {
    auto& grid = batch_a_;
    grid.clear();
    const float h = g.field_top;
    const float beat = std::max(g.floor_line_seconds, 0.05f);
    const float song_seconds = std::max(static_cast<float>(state.song_now) / 1.0e6f, 0.0f);
    const float phase = std::fmod(song_seconds / beat, 1.0f);
    for (int k = 1; k < 16; ++k) {
      const float z = static_cast<float>(k) - phase;
      if (z < 0.35f) continue;
      const float y = h + 230.0f / z;
      if (y > height) break;
      const float near = (y - h) / (height - h);
      ui::rect(grid, 0.0f, y, width, 1.0f + 2.2f * near,
               with_alpha(v.grid_across, std::min(1.0f, (y - h) / 160.0f) * 0.22f));
    }
    for (int j = -9; j <= 9; ++j) {
      const float fj = static_cast<float>(j);
      Paint::append_quad(grid, {sun_x + fj * 34.0f, h}, {sun_x + fj * 34.0f + 1.5f, h},
                         {sun_x + fj * 300.0f + 1.5f, height}, {sun_x + fj * 300.0f, height},
                         with_alpha(v.grid_along, 0.0f), with_alpha(v.grid_along, 0.26f));
    }
    paint.set_blend(Paint::Blend::Add);
    flush(paint, grid);
    paint.set_blend(Paint::Blend::Alpha);
  }
  if (level_ >= 1 && vignette_tex_ != nullptr) {
    paint.texture(vignette_tex_, SDL_FRect{0.0f, 0.0f, width, height});
  }

  // --- the road ---------------------------------------------------------------
  const float half = g.note_height / 2.0f;
  const auto depth_of = [&](SongTime time) {
    return static_cast<float>(time - state.song_now) / 1'000'000.0f * speed;
  };
  // Where a depth is on the screen. Above the judgement line the road is in
  // perspective; below it the lanes are the flat columns the input code maps
  // a touch with, and a note goes on at the speed it had when it crossed.
  const auto y_at = [&](float depth) { return depth >= 0.0f ? road.y_of(depth) : g.judge_y - depth; };
  const auto x_at = [&](float x, float depth) { return depth >= 0.0f ? road.x_of(x, depth) : x; };
  const auto scale_at = [&](float depth) { return depth >= 0.0f ? road.scale_at(depth) : 1.0f; };
  // The depth of a point on the screen: the other way round from `y_at`.
  // The screen's y grows downwards, so a point **above** the judgement line
  // (a smaller y) is further away and the road narrows there; below the line
  // the road is the flat columns the input uses.
  const auto depth_at_y = [&](float y) {
    if (y >= g.judge_y) return g.judge_y - y;
    const float span = road.judge_y - road.vanish_y;
    if (std::fabs(span) < 1e-3f) return 0.0f;
    const float scale = (y - road.vanish_y) / span;
    if (scale <= 1e-4f) return 1e6f;
    return road.camera * (1.0f / scale - 1.0f);
  };
  // The four corners of a lane's key, from its top left clockwise: a patch of
  // the road around the judgement line, in perspective above it and flat
  // below. `grow` scales it about its middle, which is what a ring does when
  // it opens.
  const float key_top = g.judge_y - g.note_height * kKeyAboveRatio;
  const float key_bottom = std::min(g.judge_y + g.note_height * kKeyBelowRatio, height);
  const float key_depth = road.camera * (g.judge_y - key_top) / (key_top - road.vanish_y);
  const auto key_patch = [&](int lane, float grow, geometry::Vec2* corners) {
    const float x0 = field.lane_x(lane) + kKeyInset;
    const float x1 = field.lane_x(lane) + g.lane_width - kKeyInset;
    const float cx = (x0 + x1) / 2.0f;
    const float cy = (key_top + key_bottom) / 2.0f;
    const auto scaled = [&](float x, float y) {
      return geometry::Vec2{cx + (x - cx) * grow, cy + (y - cy) * grow};
    };
    corners[0] = scaled(x_at(x0, key_depth), key_top);
    corners[1] = scaled(x_at(x1, key_depth), key_top);
    corners[2] = scaled(x1, key_bottom);
    corners[3] = scaled(x0, key_bottom);
  };
  // A note-shaped quad: a bar of `width` and `height` lying on the road at
  // (`centre_x`, `centre_y`). Its far edge is further away, so it is
  // narrower and it leans towards the vanishing point with the lanes.
  const auto note_quad = [&](float centre_x, float centre_y, float width, float height) {
    const float top = centre_y - height / 2.0f;
    const float far_depth = depth_at_y(top);
    const float near_depth = depth_at_y(top + height);
    const float far_s = scale_at(far_depth);
    const float near_s = scale_at(near_depth);
    NoteQuad quad;
    quad.far_x = x_at(centre_x, far_depth) - width / 2.0f * far_s;
    quad.far_w = width * far_s;
    quad.far_y = top;
    quad.near_x = x_at(centre_x, near_depth) - width / 2.0f * near_s;
    quad.near_w = width * near_s;
    quad.near_y = top + height;
    return quad;
  };
  const Hits hits = latest_hits(chart, *state.results, state.song_now, lanes);
  const auto lane_color = [&](int lane) {
    return v.lane[static_cast<std::size_t>(lane) % v.lane.size()];
  };
  const SongTime newest_age = hits.newest_hit >= 0 ? state.song_now - hits.newest_hit : -1;

  // Glass: nearly clear at the far end, dark where the notes are read. It
  // covers the whole field, the gap between the two hands included. Then the
  // rungs that come down with the notes, and the edges of the lanes.
  {
    auto& road_shapes = batch_a_;
    road_shapes.clear();
    const auto pane = [&](float x0, float x1) {
      Paint::append_quad(road_shapes, {road.x_of(x0, ahead), far_y}, {road.x_of(x1, ahead), far_y},
                         {x1, g.judge_y}, {x0, g.judge_y}, with_alpha(v.glass, 0.62f),
                         with_alpha(v.glass, 0.93f));
      Paint::append_quad(road_shapes, {x0, g.judge_y}, {x1, g.judge_y}, {x1, height}, {x0, height},
                         with_alpha(v.glass, 0.93f), with_alpha(v.glass, 0.97f));
    };
    for (int lane = 0; lane < lanes; ++lane) pane(field.lane_x(lane), field.lane_x(lane) + g.lane_width);
    if (lanes >= 2) pane(field.lane_x(lanes / 2 - 1) + g.lane_width, field.lane_x(lanes / 2));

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
        Paint::append_line(road_shapes, {road.x_of(x0, depth), y},
                           {road.x_of(x0 + g.lane_width, depth), y}, 1.0f + 2.5f * s,
                           with_alpha(v.dim, 0.08f + 0.30f * s));
      }
    }
    // The edges of the lanes: a soft one and a sharp one, brighter towards
    // the player.
    for (int lane = 0; lane < lanes; ++lane) {
      const float x0 = field.lane_x(lane);
      for (const float x : {x0, x0 + g.lane_width}) {
        const float far_x = road.x_of(x, ahead);
        for (const auto& edge : {std::pair{6.0f, 0.10f}, std::pair{1.6f, 0.50f}}) {
          const float spread = edge.first;
          Paint::append_quad(road_shapes, {far_x - spread, far_y}, {far_x + spread, far_y},
                             {x + spread, g.judge_y}, {x - spread, g.judge_y},
                             with_alpha(v.dim, edge.second * 0.2f), with_alpha(v.dim, edge.second));
        }
      }
    }
    flush(paint, road_shapes);
  }

  // The two rails of the road: cyan on the left, pink on the right, each a
  // wide faint band, a narrower one and a bright line.
  {
    auto& rails = batch_a_;
    rails.clear();
    const std::pair<float, SDL_Color> sides[2] = {{field.lane_x(0), v.rail_left},
                                                  {field.lane_x(lanes - 1) + g.lane_width, v.rail_right}};
    for (const auto& side : sides) {
      const float far_x = road.x_of(side.first, ahead);
      for (const auto& band : {std::pair{16.0f, 0.08f}, std::pair{7.0f, 0.24f}, std::pair{2.0f, 1.0f}}) {
        const float spread = band.first;
        Paint::append_quad(rails, {far_x - spread, far_y}, {far_x + spread, far_y},
                           {side.first + spread, height}, {side.first - spread, height},
                           with_alpha(side.second, band.second * 0.15f),
                           with_alpha(side.second, band.second));
      }
    }
    paint.set_blend(Paint::Blend::Add);
    flush(paint, rails);
    paint.set_blend(Paint::Blend::Alpha);
  }

  // Light in a lane: while its key is down, and for a moment after a hit.
  {
    auto& beams = batch_a_;
    beams.clear();
    for (int lane = 0; lane < lanes; ++lane) {
      const SongTime age = hits.age[static_cast<std::size_t>(lane)];
      const float flash = age >= 0 && age < kBeam && hits.grade[static_cast<std::size_t>(lane)] != Grade::Miss
                              ? 1.0f - static_cast<float>(age) / static_cast<float>(kBeam)
                              : 0.0f;
      const bool down = lane < kGameLanes && state.lane_down[static_cast<std::size_t>(lane)];
      const float amount = std::max(down ? 0.20f : 0.0f, flash * 0.50f);
      if (amount <= 0.0f) continue;
      const float x0 = field.lane_x(lane);
      const float x1 = x0 + g.lane_width;
      const float reach = 520.0f;
      Paint::append_quad(beams, {road.x_of(x0, reach), road.y_of(reach)},
                         {road.x_of(x1, reach), road.y_of(reach)}, {x1, g.judge_y}, {x0, g.judge_y},
                         with_alpha(lane_color(lane), 0.0f), with_alpha(lane_color(lane), amount));
      Paint::append_quad(beams, {x0, g.judge_y}, {x1, g.judge_y}, {x1, height}, {x0, height},
                         with_alpha(lane_color(lane), amount * 1.2f),
                         with_alpha(lane_color(lane), amount * 0.3f));
    }
    paint.set_blend(Paint::Blend::Add);
    flush(paint, beams);
    paint.set_blend(Paint::Blend::Alpha);
  }

  // The notes are baked faces cut from one atlas: a block of the lane's
  // colour, lit along the top, with a glass rim and a light tube through the
  // middle. Under each is a soft shadow, and around it a glow of its colour.
  // A hold is the same head plus a translucent column with a bright core. A
  // missed note keeps falling, in grey.
  if (!settings_.hide_notes) {
    auto& heads = batch_a_;
    auto& holds = batch_b_;
    auto& halos = batch_c_;
    auto& pops = batch_e_;
    heads.clear();
    holds.clear();
    halos.clear();
    pops.clear();
    const auto draw_note = [&](const Note& note, NoteState note_state, bool tail_on_the_way) {
      const int lane = note.lane;
      if (lane < 0 || lane >= lanes) return;
      const float raw = depth_of(note.time);
      const bool held = note_state == NoteState::Holding;
      const bool dead = note_state == NoteState::Missed;
      // A note that was not hit goes on at the speed it had when it crossed
      // the line, and is off the bottom before it is given up.
      const float depth = held ? 0.0f : raw;
      const float tail_depth = note.is_hold() ? depth_of(note.end_time) : depth;
      // Not on the road yet, or gone below the picture. A hold whose head is
      // gone still has its tail on the way.
      if (raw > ahead) return;
      const bool head_gone = !held && y_at(depth) - half > height;
      if (head_gone && !(note.is_hold() && tail_on_the_way)) return;
      const SDL_Color base = dead ? v.dead : lane_color(lane);
      if (note.is_hold()) {
        const float from = std::min(tail_depth, ahead);
        const float to = held ? 0.0f : depth;
        if (to > from) {
          const float x0 = field.lane_x(lane) + g.hold_inset;
          const float x1 = field.lane_x(lane) + g.lane_width - g.hold_inset;
          const float middle = (x0 + x1) / 2.0f;
          // The body is solid enough to read as "hold this": a bar that must
          // be kept pressed, not a tap.
          Paint::append_quad(holds, {x_at(x0, from), y_at(from)}, {x_at(x1, from), y_at(from)},
                             {x_at(x1, to), y_at(to)}, {x_at(x0, to), y_at(to)},
                             with_alpha(base, 0.25f), with_alpha(base, 0.90f));
          Paint::append_quad(holds, {x_at(middle - 5.0f, from), y_at(from)},
                             {x_at(middle + 5.0f, from), y_at(from)},
                             {x_at(middle + 5.0f, to), y_at(to)}, {x_at(middle - 5.0f, to), y_at(to)},
                             with_alpha(v.text, 0.12f), with_alpha(v.text, 0.70f));
        }
      }
      if (head_gone) return;
      const float s = scale_at(depth);
      const float y = y_at(depth);
      const float h = g.note_height * s;
      const float lane_centre = field.lane_x(lane) + g.lane_width / 2.0f;
      // The note lies on the road: its far edge is further away, so it is
      // narrower and it leans towards the vanishing point with the lanes.
      const NoteQuad shape =
          note_quad(lane_centre, y, g.lane_width - 2.0f * g.note_inset, h);
      // The tint dims the face with distance and greys a miss; the atlas
      // itself carries the lane's colour.
      const float dim = 1.0f - (1.0f - std::min(s, 1.0f)) * 0.4f;
      const SDL_FColor tint = dead ? SDL_FColor{0.42f, 0.48f, 0.58f, 1.0f}
                                   : SDL_FColor{dim, dim, dim, 1.0f};
      if (!dead) {
        // A note is a light, not an object: it has a glow, not a shadow.
        const float reach = 16.0f * s;
        append_note_sprite(halos, lane, expand_note(shape, reach),
                           SDL_FColor{1.0f, 1.0f, 1.0f, 0.45f * dim}, true);
      }
      append_note_sprite(heads, lane, shape, tint, false);
      // A hold wears a bright cap on its head: it is not a tap, it has to be
      // kept pressed. Without it the head reads like an ordinary note and the
      // player taps it, which misses the hold.
      if (note.is_hold()) {
        ui::rect(holds, shape.near_x, shape.near_y - h * 0.05f, shape.near_w,
                 std::max(1.5f, h * 0.10f), v.text);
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
    // A note that was just hit does not vanish: it swells and fades.
    for (std::size_t back = 0; back < state.results->size() && back < kJudgementLookback; ++back) {
      const Judgement& j = (*state.results)[state.results->size() - 1 - back];
      if (j.note >= chart.notes.size() || j.grade == Grade::Miss || j.tail) continue;
      const Note& note = chart.notes[j.note];
      if (note.lane < 0 || note.lane >= lanes) continue;
      const SongTime age = state.song_now - judged_at(note, j);
      if (age < 0 || age >= kPop) continue;
      const float k = static_cast<float>(age) / static_cast<float>(kPop);
      const float w = (g.lane_width - 2.0f * g.note_inset) * (1.0f + 0.45f * k);
      const float h = g.note_height * (1.0f + 0.9f * k);
      const NoteQuad pop = note_quad(field.lane_x(note.lane) + g.lane_width / 2.0f, g.judge_y, w, h);
      append_note_sprite(pops, note.lane, pop,
                         SDL_FColor{1.0f, 1.0f, 1.0f, 0.9f * (1.0f - k) * (1.0f - k)}, false);
    }
    // The hold columns, the glows, the notes that were hit and the heads:
    // three batches of the atlas around one flat one.
    if (note_atlas_ != nullptr) {
      flush(paint, holds);
      paint.set_texture_blend(note_atlas_, Paint::Blend::Add);
      paint.geometry(note_atlas_, halos.data(), static_cast<int>(halos.size()));
      paint.geometry(note_atlas_, pops.data(), static_cast<int>(pops.size()));
      paint.set_texture_blend(note_atlas_, Paint::Blend::Alpha);
      paint.geometry(note_atlas_, heads.data(), static_cast<int>(heads.size()));
    } else {
      flush(paint, holds);
    }
  }

  // On each lane the key: a patch of the road around the judgement line, in
  // perspective above it and flat below. At rest it is a faint glow with a
  // line of light where a note lands; a key that is down glows; a key that
  // was just hit is solid for a moment.
  {
    auto& keys = batch_a_;
    auto& glows = batch_b_;
    keys.clear();
    glows.clear();
    for (int lane = 0; lane < lanes; ++lane) {
      geometry::Vec2 corners[4];
      key_patch(lane, 1.0f, corners);
      const float x0 = field.lane_x(lane) + kKeyInset;
      const float x1 = field.lane_x(lane) + g.lane_width - kKeyInset;
      const bool down = lane < kGameLanes && state.lane_down[static_cast<std::size_t>(lane)];
      const SongTime age = hits.age[static_cast<std::size_t>(lane)];
      const bool struck = age >= 0 && hits.grade[static_cast<std::size_t>(lane)] != Grade::Miss;
      const float solid =
          struck ? (age < kKeySolid
                        ? 1.0f
                        : std::max(1.0f - static_cast<float>(age - kKeySolid) / static_cast<float>(kKeyFade), 0.0f))
                : 0.0f;
      const SDL_Color color = lane_color(lane);
      const SDL_Color bright = towards(color, v.text, 0.30f);
      // At rest: a faint fill, a thin outline, and a line of light where the
      // note lands.
      Paint::append_quad(keys, corners[0], corners[1], corners[2], corners[3], with_alpha(color, 0.03f),
                         with_alpha(color, 0.10f));
      append_outline(keys, corners, down ? 2.0f : 1.5f, with_alpha(color, down ? 0.95f : 0.55f));
      Paint::append_line(keys, {x0, g.judge_y}, {x1, g.judge_y}, g.note_height * kLineHalfRatio * 2.0f,
                         with_alpha(bright, 0.9f));
      if (solid > 0.0f) {
        // Solid: the whole patch in the lane's colour, brightest at the line.
        Paint::append_quad(keys, corners[0], corners[1], {x1, g.judge_y}, {x0, g.judge_y},
                           with_alpha(color, 0.92f * solid), with_alpha(bright, 0.96f * solid));
        Paint::append_quad(keys, {x0, g.judge_y}, {x1, g.judge_y}, corners[2], corners[3],
                           with_alpha(bright, 0.96f * solid), with_alpha(color, 0.92f * solid));
      }
      // A glow that only adds to what is under it: faint at rest, strong
      // while the key is down, and brightest at the line where a note lands.
      const float glow = down ? 0.50f : 0.14f + 0.30f * solid;
      Paint::append_quad(glows, corners[0], corners[1], {x1, g.judge_y}, {x0, g.judge_y},
                         with_alpha(color, glow * 0.10f), with_alpha(color, glow));
      Paint::append_quad(glows, {x0, g.judge_y}, {x1, g.judge_y}, corners[2], corners[3],
                         with_alpha(color, glow), with_alpha(color, glow * 0.55f));
    }
    flush(paint, keys);
    paint.set_blend(Paint::Blend::Add);
    flush(paint, glows);
    paint.set_blend(Paint::Blend::Alpha);

    // The judgement line: its glow, and the line itself, mint at one end,
    // white in the middle, amber at the other. Both grow with the notes.
    if (judge_tex_ != nullptr) {
      const float glow = g.note_height * kLineGlowRatio;
      paint.texture(judge_tex_, SDL_FRect{field.field_x() - 10.0f, g.judge_y - glow / 2.0f,
                                          field.field_width() + 20.0f, glow});
    }
    auto& line = batch_a_;
    line.clear();
    const float x0 = field.field_x() - 10.0f;
    const float x1 = field.field_x() + field.field_width() + 10.0f;
    const float xm = (x0 + x1) / 2.0f;
    const float half = g.note_height * kLineHalfRatio;
    const float y0 = g.judge_y - half;
    const float y1 = g.judge_y + half;
    line.insert(line.end(), {vertex(x0, y0, v.rail_left), vertex(xm, y0, v.text), vertex(xm, y1, v.text),
                             vertex(x0, y0, v.rail_left), vertex(xm, y1, v.text), vertex(x0, y1, v.rail_left),
                             vertex(xm, y0, v.text), vertex(x1, y0, v.rail_right), vertex(x1, y1, v.rail_right),
                             vertex(xm, y0, v.text), vertex(x1, y1, v.rail_right), vertex(xm, y1, v.text)});
    flush(paint, line);
  }

  // What a hit leaves behind: a burst of light on the key, two rings that
  // open around it, and sparks.
  {
    auto& sparks = batch_a_;
    auto& rings = batch_b_;
    auto& bursts = batch_c_;
    sparks.clear();
    rings.clear();
    bursts.clear();
    for (int lane = 0; lane < lanes; ++lane) {
      const SongTime age = hits.age[static_cast<std::size_t>(lane)];
      if (age < 0 || hits.grade[static_cast<std::size_t>(lane)] == Grade::Miss) continue;
      const float cx = field.lane_x(lane) + g.lane_width / 2.0f;
      if (age < kFlash) {
        // The burst: white at the first instant, the lane's colour as it fades.
        const float k = static_cast<float>(age) / static_cast<float>(kFlash);
        const float w = g.lane_width * (1.3f + 0.5f * k);
        const float h = g.note_height * (2.0f + 1.0f * k);
        append_sprite(bursts, cx - w / 2.0f, g.judge_y - h / 2.0f, w, h,
                      to_fcolor(towards(v.text, lane_color(lane), k), 0.9f * (1.0f - k) * (1.0f - k)));
      }
      // The rings are the key's own outline, opening; the second one opens
      // further and is fainter.
      geometry::Vec2 corners[4];
      if (age < kRing) {
        const float k = static_cast<float>(age) / static_cast<float>(kRing);
        key_patch(lane, 1.0f + 0.8f * k, corners);
        append_outline(rings, corners, 4.0f * (1.0f - k) + 1.0f, with_alpha(lane_color(lane), 0.95f * (1.0f - k)));
      }
      if (age < kRingSlow) {
        const float k = static_cast<float>(age) / static_cast<float>(kRingSlow);
        key_patch(lane, 1.0f + 1.3f * k, corners);
        append_outline(rings, corners, 3.0f * (1.0f - k) + 1.0f,
                       with_alpha(lane_color(lane), 0.5f * (1.0f - k) * (1.0f - k)));
      }
    }
    // The sparks of the latest hits: fourteen a hit, each on a path of its
    // own and drawn as a streak along it.
    for (std::size_t back = 0; back < state.results->size() && back < kJudgementLookback; ++back) {
      const Judgement& j = (*state.results)[state.results->size() - 1 - back];
      if (j.note >= chart.notes.size() || j.grade == Grade::Miss || j.tail) continue;
      const Note& note = chart.notes[j.note];
      if (note.lane < 0 || note.lane >= lanes) continue;
      const SongTime age = state.song_now - judged_at(note, j);
      if (age < 0 || age >= kSparks) continue;
      const float a = static_cast<float>(age) / 1.0e6f;
      const float k = a / (static_cast<float>(kSparks) / 1.0e6f);
      const float cx = field.lane_x(note.lane) + g.lane_width / 2.0f;
      for (int i = 0; i < 14; ++i) {
        const std::uint32_t seed = j.note * 64u + static_cast<std::uint32_t>(i);
        const float r1 = scatter(seed);
        const float r2 = scatter(seed + 977u);
        const float angle = -kPi * (0.06f + 0.88f * r1);
        const float velocity = 300.0f + 620.0f * r2;
        const auto place = [&](float t) {
          return geometry::Vec2{cx + std::cos(angle) * velocity * t,
                                g.judge_y + std::sin(angle) * velocity * t + 900.0f * t * t};
        };
        Paint::append_line(sparks, place(std::max(a - 0.035f, 0.0f)), place(a), 1.5f + 2.5f * (1.0f - k),
                           with_alpha(i % 3 != 0 ? lane_color(note.lane) : v.text,
                                      0.9f * std::pow(1.0f - k, 1.5f)));
      }
    }
    flush(paint, rings);
    paint.set_blend(Paint::Blend::Add);
    if (burst_tex_ != nullptr) {
      paint.geometry(burst_tex_, bursts.data(), static_cast<int>(bursts.size()));
    }
    flush(paint, sparks);
    paint.set_blend(Paint::Blend::Alpha);
  }

  // --- the words and the numbers ----------------------------------------------
  const Font& mono = frame.resources.mono();
  const Font& hud = frame.resources.hud();
  const Font& digits = frame.resources.combo();
  const Font& word = frame.resources.judge();
  const Score& score = *state.score;
  // The words follow the language of the menu.
  const view_text::Strings& words =
      settings_.language == "chinese" ? view_text::kChinese : view_text::kEnglish;
  char text[200];

  // The song's progress along the top edge, amber to mint.
  {
    auto& bar = batch_a_;
    bar.clear();
    const float progress =
        state.song_end > 0
            ? std::clamp(static_cast<float>(state.song_now) / static_cast<float>(state.song_end),
                         0.0f, 1.0f)
            : 0.0f;
    ui::rect(bar, 0.0f, 0.0f, width, 3.0f, with_alpha(v.dim, 0.14f));
    if (progress > 0.0f) {
      const float x = width * progress;
      bar.insert(bar.end(), {vertex(0.0f, 0.0f, v.rail_right), vertex(x, 0.0f, v.rail_left),
                             vertex(x, 3.0f, v.rail_left), vertex(0.0f, 0.0f, v.rail_right),
                             vertex(x, 3.0f, v.rail_left), vertex(0.0f, 3.0f, v.rail_right)});
    }
    flush(paint, bar);
  }

  // The score, the accuracy and the time, top left; the four counts under
  // them, each in the colour of its judgement.
  mono.draw(paint, 40.0f, 24.0f, words.score, v.dim);
  std::snprintf(text, sizeof(text), "%07d", score.points);
  hud.draw(paint, 38.0f, 40.0f, text, v.text, v.rail_left, 1.8f, 0.0f, 0.2f);
  const double seconds = std::max(static_cast<double>(state.song_now) / 1e6, 0.0);
  const double total = static_cast<double>(state.song_end) / 1e6;
  // A hit is whole, a great two thirds of it, a good a third.
  const double accuracy =
      score.judged > 0
          ? 100.0 * (score.perfect + 0.667 * score.great + 0.333 * score.good) / score.judged
          : 100.0;
  std::snprintf(text, sizeof(text), "%s %.2f%%   %d:%02d / %d:%02d", words.accuracy, accuracy,
                static_cast<int>(seconds) / 60, static_cast<int>(seconds) % 60,
                static_cast<int>(total) / 60, static_cast<int>(total) % 60);
  mono.draw(paint, 40.0f, 92.0f, text, v.dim);
  {
    const char* const labels[4] = {words.perfect, words.great, words.good, words.miss};
    const int counts[4] = {score.perfect, score.great, score.good, score.miss};
    const SDL_Color count_colors[4] = {v.grade_perfect, v.grade_great, v.grade_good, v.grade_miss};
    for (int i = 0; i < 4; ++i) {
      const float x = 40.0f + static_cast<float>(i) * 118.0f;
      mono.draw(paint, x, 118.0f, labels[i], with_alpha(count_colors[i], 0.85f));
      std::snprintf(text, sizeof(text), "%d", counts[i]);
      mono.draw(paint, x, 134.0f, text, count_colors[i], 1.3f);
    }
  }

  // The song, top right.
  const std::string title = chart.title.empty() ? std::string("harker") : chart.title;
  hud.draw(paint, width - 40.0f - hud.measure(title, 0.75f), 22.0f, title, v.text, 0.75f);

  // The combo, in the middle of the road, knocked by a hit.
  if (score.combo > 0) {
    const bool knocked = newest_age >= 0 && newest_age < kComboPunch;
    std::snprintf(text, sizeof(text), "%d", score.combo);
    const float scale = knocked ? 0.78f : 0.70f;
    digits.draw(paint, width / 2.0f - digits.measure(text, scale) / 2.0f, knocked ? 184.0f : 188.0f,
                text, v.text, v.rail_right, scale, 0.0f, 0.2f);
    const float label_width = mono.measure(words.combo, 1.0f, 0.6f);
    mono.draw(paint, width / 2.0f - label_width / 2.0f, 262.0f, words.combo, v.text, 1.0f, 0.6f);
  }

  // The latest judgement, as a word with its colour split, and how far off
  // the hit was under it. It is there, and then it is not.
  if (state.has_judgement && !state.results->empty()) {
    const Judgement& last = state.results->back();
    if (last.note < chart.notes.size()) {
      const SongTime age = state.song_now - judged_at(chart.notes[last.note], last);
      if (age >= 0 && age < kWord) {
        const char* name = words.miss;
        switch (last.grade) {
          case Grade::Perfect: name = words.perfect; break;
          case Grade::Great: name = words.great; break;
          case Grade::Good: name = words.good; break;
          case Grade::Miss: break;
        }
        // It arrives larger than it stays, and fades at the end.
        const float pop = 1.0f + 0.28f * std::max(0.0f, 1.0f - static_cast<float>(age) / 80'000.0f);
        const float alpha =
            age < 300'000 ? 1.0f : 1.0f - static_cast<float>(age - 300'000) / 150'000.0f;
        const float scale = 0.75f * pop;
        const float x = width / 2.0f - word.measure(name, scale) / 2.0f;
        const float y = 300.0f - (pop - 1.0f) * 18.0f;
        const SDL_Color cyan = with_alpha(v.rail_left, 0.85f * alpha);
        const SDL_Color pink = with_alpha(v.rail_right, 0.85f * alpha);
        const SDL_Color face = with_alpha(grade_color(v, last.grade), alpha);
        word.draw(paint, x - 3.0f, y, name, cyan, cyan, scale, 0.0f, 0.2f);
        word.draw(paint, x + 3.0f, y, name, pink, pink, scale, 0.0f, 0.2f);
        word.draw(paint, x, y, name, face, face, scale, 0.0f, 0.2f);
        if (last.grade != Grade::Miss && !last.tail) {
          // Early is cyan, late is pink.
          std::snprintf(text, sizeof(text), "%+.1f ms", static_cast<double>(last.delta) / 1000.0);
          mono.draw(paint, width / 2.0f - mono.measure(text) / 2.0f, 346.0f, text,
                    with_alpha(last.delta < 0 ? v.rail_left : v.rail_right, alpha));
        }
      }
    }
  }

  if (settings_.show_fps) {
    std::snprintf(text, sizeof(text), "fps  %5.1f", static_cast<double>(fps_));
    mono.draw(paint, width - 20.0f - mono.measure(text), height - 20.0f - mono.height(), text, v.dim);
  }

  // The count to the start of the song: a big number over the empty road.
  if (counting_) {
    const std::int64_t left = countdown_end_ns_ - frame.now_ns;
    if (left > 0) {
      std::snprintf(text, sizeof(text), "%d", static_cast<int>((left + 999'999'999) / 1'000'000'000));
      const float scale = 0.8f;
      digits.draw(paint, width / 2.0f - digits.measure(text, scale) / 2.0f,
                  (g.field_top + g.judge_y) / 2.0f - digits.height() * scale * 0.5f, text, v.text,
                  v.rail_right, scale, 0.0f, 0.2f);
    }
  }

  // What a developer wants to see, and a player does not.
  if (settings_.debug) {
    const float line_height = mono.height() + 4.0f;
    float y = height - 20.0f - mono.height();
    const float at = 20.0f;
    // The calls of the frame before this line was drawn.
    std::snprintf(text, sizeof(text), "draws  %llu",
                  static_cast<unsigned long long>(paint.draw_calls()));
    mono.draw(paint, at, y, text, v.dim);
    y -= line_height;
    if (state.clock != nullptr) {
      const ClockStats& stats = state.clock->stats();
      std::snprintf(text, sizeof(text), "clock  err %+5lld us   samples %u   snaps %u",
                    static_cast<long long>(stats.last_error), stats.samples, stats.snaps);
      mono.draw(paint, at, y, text, state.clock->locked() ? v.dim : v.grade_good);
      y -= line_height;
    }
    std::snprintf(text, sizeof(text), "audio  %s  %d Hz", state.audio_name, state.sample_rate);
    mono.draw(paint, at, y, text, v.dim);
  }

  // The last thing over everything: the scanlines of a cathode-ray tube.
  if (level_ >= 2 && scan_tex_ != nullptr) {
    paint.texture(scan_tex_, SDL_FRect{0.0f, 0.0f, width, height});
  }
}

}  // namespace harker::app
