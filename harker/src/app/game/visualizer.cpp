#include "app/game/visualizer.hpp"

#include <algorithm>
#include <cmath>

namespace harker::app::game {
namespace {

constexpr float kPi = 3.14159265358979323846f;

// How much of the picture is left after a sixtieth of a second.
constexpr float kDecay = 0.978f;

// The grain: about one pixel in ten is darkened to this share of itself.
// Drawn sixty times a second, that is the decay: the picture keeps
// `kGrainDark` to the power of `kGrainShare` of itself. (The grain can only
// darken, so it, and not the warp, is what makes the picture fade.)
constexpr float kGrainDark = 0.80f;
constexpr float kGrainShare = 0.10f;
constexpr float kGrainInterval = 1.0f / 60.0f;

// The warp, per frame at 60 fps. The zoom is how much further out the last
// frame is sampled, so the picture moves inwards; the turn and the twist are
// how far it is rotated: the same everywhere, and more the further from the
// middle.
constexpr float kZoom = 0.0070f;
constexpr float kTurn = 0.0010f;
constexpr float kTwist = 0.0035f;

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
      const Uint8 grey = (seed >> 24) % 256u < dark ? static_cast<Uint8>(kGrainDark * 255.0f) : 255;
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

void Visualizer::draw(Paint& paint, const Theme::Color::Vapor& v, const Spectrum& spectrum, float time,
                      float dt, float ink, int level, float sun_x, float sun_y, int width, int height) {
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

  // The ink. Soft blobs around the middle: each is drawn out into a stream,
  // and the waveform moves them in and out, so the streams ripple.
  ink_.clear();
  const float energy = 0.45f + 0.45f * spectrum.rms();
  const float streams = static_cast<float>(v.ink.size());
  for (std::size_t k = 0; k < v.ink.size(); ++k) {
    const float fk = static_cast<float>(k);
    const float wave = spectrum.wave()[(k * 36) % Spectrum::kWave];
    const float angle = fk * (2.0f * kPi / streams) + time * 0.11f + 0.35f * std::sin(time * 0.23f + fk);
    const float reach = 380.0f + 110.0f * std::sin(time * 0.17f + fk * 2.1f) + 80.0f * wave;
    const float size = 48.0f + 34.0f * spectrum.bass() + 30.0f * std::fabs(wave);
    const geometry::Vec2 centre{(sun_x + std::cos(angle) * reach * 1.45f) * sx,
                                (sun_y + std::sin(angle) * reach) * sy};
    Paint::append_glow(ink_, centre, size * sx,
                       with_alpha(v.ink[k], (0.028f + 0.060f * energy) * frames * ink));
  }
  if (level >= 2) {
    // Squiggly rings whose radius is the live waveform.
    const struct {
      float radius;
      float swing;
      SDL_Color color;
      float thickness;
    } rings[2] = {{250.0f, 95.0f, v.rail_left, 4.8f}, {170.0f, 65.0f, v.rail_right, 4.0f}};
    constexpr int kSteps = 120;
    for (int k = 0; k < 2; ++k) {
      const SDL_Color color = with_alpha(rings[k].color, 0.06f * energy * frames * ink);
      geometry::Vec2 previous{};
      for (int i = 0; i <= kSteps; ++i) {
        const float a = static_cast<float>(i) / static_cast<float>(kSteps) * 2.0f * kPi;
        const float wave = spectrum.wave()[(i * 2 + k * 37) % static_cast<int>(Spectrum::kWave)] +
                           0.5f * spectrum.wave()[(i * 5 + k * 91) % static_cast<int>(Spectrum::kWave)];
        const float r = rings[k].radius + wave * rings[k].swing * (0.6f + spectrum.bass());
        const geometry::Vec2 point{(sun_x + std::cos(a) * r * 1.3f) * sx,
                                   (sun_y + std::sin(a) * r * 0.9f) * sy};
        if (i > 0) Paint::append_line(ink_, previous, point, rings[k].thickness * sx, color);
        previous = point;
      }
    }
  }

  // The last frame through the warp, dimmed; the grain over it; the ink.
  paint.set_texture_blend(front_, Paint::Blend::Alpha);
  paint.geometry(front_, mesh_.data(), static_cast<int>(mesh_.size()));
  if (grain_now) paint.geometry(grain_, grain_mesh_.data(), static_cast<int>(grain_mesh_.size()));
  paint.set_blend(Paint::Blend::Add);
  paint.geometry(ink_.data(), static_cast<int>(ink_.size()));
  paint.set_blend(Paint::Blend::Alpha);
  paint.set_target(nullptr);
  std::swap(front_, back_);

  // Onto the canvas, as light.
  paint.set_texture_blend(front_, Paint::Blend::Add);
  paint.texture(front_, SDL_FRect{0.0f, 0.0f, w, h});
  paint.set_texture_blend(front_, Paint::Blend::Alpha);
}

}  // namespace harker::app::game
