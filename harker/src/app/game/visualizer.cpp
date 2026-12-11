#include "app/game/visualizer.hpp"

#include <algorithm>
#include <cmath>

namespace harker::app::game {
namespace {

constexpr float kPi = 3.14159265358979323846f;

// How much of the picture is left after a sixtieth of a second. Short, so
// that the picture is the music now and not a smear of the last second.
constexpr float kDecay = 0.9312f;  // kGrainDark to the power of kGrainShare

// The grain: one pixel in five is darkened to this share of itself. Drawn
// sixty times a second, that is the decay: the picture keeps `kGrainDark` to
// the power of `kGrainShare` of itself. (The grain can only darken, so it,
// and not the warp, is what makes the picture fade.)
constexpr float kGrainDark = 0.70f;
constexpr float kGrainShare = 0.20f;
constexpr float kGrainInterval = 1.0f / 60.0f;

// The warp, per frame at 60 fps. The zoom is how much further out the last
// frame is sampled, so the picture moves inwards; the turn and the twist are
// how far it is rotated: the same everywhere, and more the further from the
// middle.
constexpr float kZoom = 0.0070f;
constexpr float kTurn = 0.0010f;
constexpr float kTwist = 0.0035f;

// The ink. Rays: one for each band of the spectrum on each side of the road.
// They start at the road's edge a little below the sun and fan out from
// there, the bass level with the picture and the treble pointing down the
// road, each as long as its band is loud.
constexpr float kRayDrop = 50.0f;                  // how far below the sun's middle they start
constexpr float kRayFrom = 3.0f * kPi / 180.0f;    // the bass: nearly level with the picture
constexpr float kRayTo = 65.0f * kPi / 180.0f;     // the treble: pointing down the road
constexpr float kRayInner = 30.0f;                 // a little way out, so that the fan has no knot
constexpr float kRayLength = 300.0f;               // how far the loudest band reaches
constexpr float kRayWidth = 4.0f;
// A band's level is raised to this power before it is drawn: the quiet bands
// come up, so that the fan is never empty between two beats.
constexpr float kLift = 0.6f;

// What each level works at: the size of the buffer, and the grid the warp is
// drawn through.
struct Size {
  int width;
  int height;
  int columns;
  int rows;
};
constexpr Size kSizes[] = {{0, 0, 0, 0}, {320, 180, 24, 14}, {480, 270, 40, 23}};

SDL_Color with_alpha(SDL_Color color, float alpha) {
  color.a = static_cast<Uint8>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
  return color;
}

// A colour moved towards `other` by `amount`, 0 to 1.
SDL_Color mix(SDL_Color color, SDL_Color other, float amount) {
  const auto channel = [amount](Uint8 from, Uint8 to) {
    return static_cast<Uint8>(from + (static_cast<float>(to) - from) * amount);
  };
  return SDL_Color{channel(color.r, other.r), channel(color.g, other.g), channel(color.b, other.b), 255};
}

// A grain texture as large as the buffer: mostly white, with a dark pixel
// here and there. Drawn through the warp it darkens the picture unevenly,
// and because it is sampled where the last frame was sampled, the grain
// travels with it.
SDL_Texture* make_grain(SDL_Renderer* renderer, int width, int height) {
  SDL_Surface* surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
  if (surface == nullptr) return nullptr;
  std::uint32_t seed = 0x2545F491u;
  const std::uint32_t dark = static_cast<std::uint32_t>(kGrainShare * 256.0f);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      seed = seed * 1664525u + 1013904223u;
      const Uint8 grey = (seed >> 24) < dark ? static_cast<Uint8>(kGrainDark * 255.0f) : 255;
      SDL_WriteSurfacePixel(surface, x, y, grey, grey, grey, 255);
    }
  }
  SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
  SDL_DestroySurface(surface);
  if (texture != nullptr) {
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_MOD);
  }
  return texture;
}

}  // namespace

Visualizer::~Visualizer() {
  if (front_ != nullptr) SDL_DestroyTexture(front_);
  if (back_ != nullptr) SDL_DestroyTexture(back_);
  if (grain_ != nullptr) SDL_DestroyTexture(grain_);
}

void Visualizer::clear() { forget_ = true; }

void Visualizer::ensure(Paint& paint, int level) {
  if (front_ != nullptr && level_ == level) return;
  if (front_ != nullptr) SDL_DestroyTexture(front_);
  if (back_ != nullptr) SDL_DestroyTexture(back_);
  if (grain_ != nullptr) SDL_DestroyTexture(grain_);
  front_ = nullptr;
  back_ = nullptr;
  grain_ = nullptr;
  level_ = level;
  forget_ = true;
  if (level < 1 || level > 2) return;

  const Size size = kSizes[level];
  front_ = paint.create_target(size.width, size.height);
  back_ = paint.create_target(size.width, size.height);
  grain_ = make_grain(paint.renderer(), size.width, size.height);
  if (front_ == nullptr || back_ == nullptr || grain_ == nullptr) return;

  // The grid, as two triangles a cell, clockwise from the top left corner.
  const std::size_t across = static_cast<std::size_t>(size.columns) + 1;
  const std::size_t down = static_cast<std::size_t>(size.rows) + 1;
  const auto node = [across](std::size_t column, std::size_t row) {
    return static_cast<std::uint16_t>(row * across + column);
  };
  nodes_.clear();
  for (std::size_t row = 0; row < down; ++row) {
    for (std::size_t column = 0; column < across; ++column) {
      nodes_.push_back(SDL_FPoint{static_cast<float>(column) / static_cast<float>(size.columns),
                                  static_cast<float>(row) / static_cast<float>(size.rows)});
    }
  }
  mesh_.clear();
  grain_mesh_.clear();
  node_of_.clear();
  mesh_.reserve(static_cast<std::size_t>(size.columns) * static_cast<std::size_t>(size.rows) * 6);
  for (std::size_t row = 0; row < static_cast<std::size_t>(size.rows); ++row) {
    for (std::size_t column = 0; column < static_cast<std::size_t>(size.columns); ++column) {
      const std::uint16_t corners[6] = {node(column, row),         node(column + 1, row),
                                        node(column + 1, row + 1), node(column, row),
                                        node(column + 1, row + 1), node(column, row + 1)};
      for (const std::uint16_t at : corners) {
        mesh_.push_back(SDL_Vertex{nodes_[at], SDL_FColor{1.0f, 1.0f, 1.0f, 1.0f}, SDL_FPoint{0.0f, 0.0f}});
        grain_mesh_.push_back(mesh_.back());
        node_of_.push_back(at);
      }
    }
  }
  moved_.assign(across * down, SDL_FPoint{0.0f, 0.0f});
}

void Visualizer::draw(Paint& paint, const Theme::Color::Vapor& v, const Spectrum& spectrum, float dt,
                      float ink, int level, float sun_x, float sun_y, float spread, int width,
                      int height) {
  if (level <= 0) return;
  ensure(paint, level);
  if (front_ == nullptr || back_ == nullptr || grain_ == nullptr) return;

  // How much of a 60 fps frame this one is: the picture is the same at any
  // frame rate.
  const float frames = std::clamp(dt, 0.0f, 0.1f) * 60.0f;
  const float zoom = 1.0f + kZoom * (0.7f + 0.6f * spectrum.bass()) * frames;
  const float turn = kTurn * (1.0f + 2.0f * spectrum.rms()) * frames;
  const float twist = kTwist * (0.3f + spectrum.mid()) * frames;

  // A new picture starts from nothing.
  if (forget_) {
    paint.set_target(front_);
    paint.clear(SDL_Color{0, 0, 0, 255});
    forget_ = false;
  }
  paint.set_target(back_);
  paint.clear(SDL_Color{0, 0, 0, 255});

  // What the renderer takes for the buffer: its own pixels, or the canvas's
  // logical pixels when it scales a target the way it scales the window.
  // Everything below is placed in the canvas's pixels and multiplied by
  // this.
  const SDL_FPoint target = paint.target_size();
  const float w = static_cast<float>(width);
  const float h = static_cast<float>(height);
  const float sx = target.x / w;
  const float sy = target.y / h;

  // Where every point of the grid finds the last frame: further out, and
  // turned. This is in the buffer's own 0 to 1.
  const float radius = w * 0.5f;
  for (std::size_t i = 0; i < nodes_.size(); ++i) {
    const float dx = nodes_[i].x * w - sun_x;
    const float dy = nodes_[i].y * h - sun_y;
    const float r = std::sqrt(dx * dx + dy * dy) * zoom;
    const float a = std::atan2(dy, dx) + turn + twist * r / radius;
    moved_[i] = SDL_FPoint{(sun_x + std::cos(a) * r) / w, (sun_y + std::sin(a) * r) / h};
  }
  // The grain is drawn sixty times a second, whatever the frame rate, and
  // takes the decay with it. On the frames in between the warp leaves the
  // picture alone; a frame that is longer than a sixtieth takes what is
  // left of the decay in the warp.
  grain_clock_ += dt;
  const bool grain_now = grain_clock_ >= kGrainInterval - 1.0e-4f;
  if (grain_now) grain_clock_ = std::fmod(grain_clock_, kGrainInterval);
  const float keep = grain_now ? std::pow(kDecay, std::max(frames - 1.0f, 0.0f)) : 1.0f;
  for (std::size_t i = 0; i < mesh_.size(); ++i) {
    const std::size_t node = node_of_[i];
    const SDL_FPoint at{nodes_[node].x * target.x, nodes_[node].y * target.y};
    mesh_[i].position = at;
    mesh_[i].tex_coord = moved_[node];
    mesh_[i].color = SDL_FColor{1.0f, 1.0f, 1.0f, keep};
    grain_mesh_[i].position = at;
    grain_mesh_[i].tex_coord = moved_[node];
  }

  // The ink is the music itself, drawn where the road does not cover it. A
  // ray is as long as its band is loud, so it is drawn straight onto the
  // canvas, where its brightness is its own; a faint copy goes into the
  // buffer, where it leaves the trail.
  ink_.clear();
  rays_.clear();
  const float amount = frames * ink;
  const auto& bands = spectrum.bands();
  const float origin_y = sun_y + kRayDrop;
  for (int side = -1; side <= 1; side += 2) {
    const float origin_x = sun_x + static_cast<float>(side) * spread;
    for (std::size_t b = 0; b < Spectrum::kBands; ++b) {
      const float level = std::pow(bands[b], kLift);
      if (level < 0.03f) continue;
      const float t = static_cast<float>(b) / static_cast<float>(Spectrum::kBands - 1);
      const float angle = kRayFrom + (kRayTo - kRayFrom) * t;
      const float dx = static_cast<float>(side) * std::cos(angle);
      const float dy = std::sin(angle);
      const float reach = kRayInner + kRayLength * level;
      // Amber for the bass, mint for the middle, blue for the treble.
      const SDL_Color color =
          mix(mix(v.ink[0], v.ink[1], std::min(t * 2.0f, 1.0f)), v.ink[2], std::max(t * 2.0f - 1.0f, 0.0f));
      // The ray fades in from the road's edge and is brightest at its tip.
      const float bright = (0.14f + 0.60f * level) * ink;
      const float trail = (0.010f + 0.030f * level) * amount;
      const geometry::Vec2 across{-dy * kRayWidth * 0.5f, dx * kRayWidth * 0.5f};
      const geometry::Vec2 from{origin_x + dx * kRayInner, origin_y + dy * kRayInner};
      const geometry::Vec2 to{origin_x + dx * reach, origin_y + dy * reach};
      Paint::append_quad(rays_, {from.x - across.x, from.y - across.y},
                         {from.x + across.x, from.y + across.y}, {to.x + across.x, to.y + across.y},
                         {to.x - across.x, to.y - across.y}, with_alpha(color, bright * 0.12f),
                         with_alpha(color, bright));
      Paint::append_quad(ink_, {(from.x - across.x) * sx, (from.y - across.y) * sy},
                         {(from.x + across.x) * sx, (from.y + across.y) * sy},
                         {(to.x + across.x) * sx, (to.y + across.y) * sy},
                         {(to.x - across.x) * sx, (to.y - across.y) * sy}, with_alpha(color, trail * 0.2f),
                         with_alpha(color, trail));
    }
  }

  // The last frame through the warp; the grain over it; the ink.
  paint.set_texture_blend(front_, Paint::Blend::Alpha);
  paint.geometry(front_, mesh_.data(), static_cast<int>(mesh_.size()));
  if (grain_now) paint.geometry(grain_, grain_mesh_.data(), static_cast<int>(grain_mesh_.size()));
  paint.set_blend(Paint::Blend::Add);
  paint.geometry(ink_.data(), static_cast<int>(ink_.size()));
  paint.set_blend(Paint::Blend::Alpha);
  paint.set_target(nullptr);
  std::swap(front_, back_);

  // Onto the canvas, as light: the trail first, then the music as it is now.
  paint.set_texture_blend(front_, Paint::Blend::Add);
  paint.texture(front_, SDL_FRect{0.0f, 0.0f, w, h});
  paint.set_texture_blend(front_, Paint::Blend::Alpha);
  paint.set_blend(Paint::Blend::Add);
  paint.geometry(rays_.data(), static_cast<int>(rays_.size()));
  paint.set_blend(Paint::Blend::Alpha);
}

}  // namespace harker::app::game
