#include "app/paint.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace harker::app {
namespace {

SDL_FColor to_fcolor(SDL_Color color) {
  return SDL_FColor{static_cast<float>(color.r) / 255.0f, static_cast<float>(color.g) / 255.0f,
                    static_cast<float>(color.b) / 255.0f, static_cast<float>(color.a) / 255.0f};
}

void append_triangle(std::vector<SDL_Vertex>& out, SDL_FPoint a, SDL_FPoint b, SDL_FPoint c,
                     SDL_FColor color) {
  out.push_back(SDL_Vertex{{a.x, a.y}, color, {0.0f, 0.0f}});
  out.push_back(SDL_Vertex{{b.x, b.y}, color, {0.0f, 0.0f}});
  out.push_back(SDL_Vertex{{c.x, c.y}, color, {0.0f, 0.0f}});
}

}  // namespace

void Paint::append_rect(std::vector<SDL_Vertex>& out, const SDL_FRect& rect, SDL_Color color) {
  const SDL_FColor c = to_fcolor(color);
  const float x0 = rect.x;
  const float y0 = rect.y;
  const float x1 = rect.x + rect.w;
  const float y1 = rect.y + rect.h;
  append_triangle(out, {x0, y0}, {x1, y0}, {x1, y1}, c);
  append_triangle(out, {x0, y0}, {x1, y1}, {x0, y1}, c);
}

void Paint::append_fade(std::vector<SDL_Vertex>& out, const SDL_FRect& rect, SDL_Color top,
                 SDL_Color bottom) {
  const SDL_FColor t = to_fcolor(top);
  const SDL_FColor b = to_fcolor(bottom);
  const float x0 = rect.x;
  const float y0 = rect.y;
  const float x1 = rect.x + rect.w;
  const float y1 = rect.y + rect.h;
  out.push_back(SDL_Vertex{{x0, y0}, t, {0.0f, 0.0f}});
  out.push_back(SDL_Vertex{{x1, y0}, t, {0.0f, 0.0f}});
  out.push_back(SDL_Vertex{{x1, y1}, b, {0.0f, 0.0f}});
  out.push_back(SDL_Vertex{{x0, y0}, t, {0.0f, 0.0f}});
  out.push_back(SDL_Vertex{{x1, y1}, b, {0.0f, 0.0f}});
  out.push_back(SDL_Vertex{{x0, y1}, b, {0.0f, 0.0f}});
}

void Paint::append_polygon(std::vector<SDL_Vertex>& out, const geometry::Vec2* corners,
                    std::size_t count, SDL_Color color) {
  if (corners == nullptr || count < 3) return;
  // The pieces a screen draws are small: a few of them a frame, with their
  // triangles worked out on the stack.
  constexpr std::size_t kMaxCorners = 32;
  if (count > kMaxCorners) return;
  geometry::Vec2 points[(kMaxCorners - 2) * 3];
  const std::size_t written = geometry::convex_triangles(corners, count, points);
  const SDL_FColor c = to_fcolor(color);
  for (std::size_t i = 0; i < written; ++i) {
    out.push_back(SDL_Vertex{{points[i].x, points[i].y}, c, {0.0f, 0.0f}});
  }
}

void Paint::append_quad(std::vector<SDL_Vertex>& out, geometry::Vec2 a, geometry::Vec2 b,
                        geometry::Vec2 c, geometry::Vec2 d, SDL_Color top, SDL_Color bottom) {
  const SDL_FColor t = to_fcolor(top);
  const SDL_FColor bt = to_fcolor(bottom);
  out.push_back(SDL_Vertex{{a.x, a.y}, t, {0.0f, 0.0f}});
  out.push_back(SDL_Vertex{{b.x, b.y}, t, {0.0f, 0.0f}});
  out.push_back(SDL_Vertex{{c.x, c.y}, bt, {0.0f, 0.0f}});
  out.push_back(SDL_Vertex{{a.x, a.y}, t, {0.0f, 0.0f}});
  out.push_back(SDL_Vertex{{c.x, c.y}, bt, {0.0f, 0.0f}});
  out.push_back(SDL_Vertex{{d.x, d.y}, bt, {0.0f, 0.0f}});
}

void Paint::append_glow(std::vector<SDL_Vertex>& out, geometry::Vec2 centre, float radius,
                        SDL_Color color) {
  constexpr int kSegments = 32;
  const SDL_FColor middle = to_fcolor(color);
  const SDL_FColor rim = {middle.r, middle.g, middle.b, 0.0f};
  for (int i = 0; i < kSegments; ++i) {
    const float from = 6.2831853f * static_cast<float>(i) / static_cast<float>(kSegments);
    const float to = 6.2831853f * static_cast<float>(i + 1) / static_cast<float>(kSegments);
    out.push_back(SDL_Vertex{{centre.x, centre.y}, middle, {0.0f, 0.0f}});
    out.push_back(
        SDL_Vertex{{centre.x + radius * std::cos(from), centre.y + radius * std::sin(from)}, rim,
                   {0.0f, 0.0f}});
    out.push_back(
        SDL_Vertex{{centre.x + radius * std::cos(to), centre.y + radius * std::sin(to)}, rim,
                   {0.0f, 0.0f}});
  }
}

void Paint::append_line(std::vector<SDL_Vertex>& out, geometry::Vec2 a, geometry::Vec2 b,
                 float thickness, SDL_Color color) {
  const std::array<geometry::Vec2, 6> quad = geometry::line_quad(a, b, thickness);
  const SDL_FColor c = to_fcolor(color);
  for (const geometry::Vec2& point : quad) {
    out.push_back(SDL_Vertex{{point.x, point.y}, c, {0.0f, 0.0f}});
  }
}

namespace {

SDL_BlendMode to_sdl(Paint::Blend blend) {
  switch (blend) {
    case Paint::Blend::Add: return SDL_BLENDMODE_ADD;
    case Paint::Blend::Multiply: return SDL_BLENDMODE_MOD;
    case Paint::Blend::Alpha: break;
  }
  return SDL_BLENDMODE_BLEND;
}

}  // namespace

void Paint::init(SDL_Renderer* renderer) {
  renderer_ = renderer;
  // One place sets the state of the renderer, so no screen has to remember
  // to put it back the way it found it.
  SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
}

void Paint::set_blend(Blend blend) { SDL_SetRenderDrawBlendMode(renderer_, to_sdl(blend)); }

void Paint::set_texture_blend(SDL_Texture* texture, Blend blend) {
  if (texture != nullptr) SDL_SetTextureBlendMode(texture, to_sdl(blend));
}

SDL_FPoint Paint::target_size() const {
  // The current target in pixels: the texture that is being drawn into, or
  // the window.
  float pixels_w = 0.0f;
  float pixels_h = 0.0f;
  if (SDL_Texture* target = SDL_GetRenderTarget(renderer_)) {
    SDL_GetTextureSize(target, &pixels_w, &pixels_h);
  } else {
    int w = 0;
    int h = 0;
    SDL_GetRenderOutputSize(renderer_, &w, &h);
    pixels_w = static_cast<float>(w);
    pixels_h = static_cast<float>(h);
  }
  // What one unit of a drawing call comes to in those pixels.
  float scale_x = 1.0f;
  float scale_y = 1.0f;
  SDL_GetRenderScale(renderer_, &scale_x, &scale_y);
  return SDL_FPoint{scale_x > 0.0f ? pixels_w / scale_x : pixels_w,
                    scale_y > 0.0f ? pixels_h / scale_y : pixels_h};
}

SDL_Texture* Paint::create_target(int width, int height) {
  SDL_Texture* target =
      SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, width, height);
  if (target != nullptr) {
    SDL_SetTextureBlendMode(target, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(target, SDL_SCALEMODE_LINEAR);
  }
  return target;
}

void Paint::set_target(SDL_Texture* target) { SDL_SetRenderTarget(renderer_, target); }

void Paint::clear(SDL_Color color) {
  SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
  SDL_RenderClear(renderer_);
  ++draw_calls_;
}

void Paint::fill(const SDL_FRect& rect, SDL_Color color) {
  SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
  SDL_RenderFillRect(renderer_, &rect);
  ++draw_calls_;
}

void Paint::frame(const SDL_FRect& rect, SDL_Color color, float thickness) {
  const float t = std::max(thickness, 1.0f);
  fill(SDL_FRect{rect.x, rect.y, rect.w, t}, color);
  fill(SDL_FRect{rect.x, rect.y + rect.h - t, rect.w, t}, color);
  fill(SDL_FRect{rect.x, rect.y, t, rect.h}, color);
  fill(SDL_FRect{rect.x + rect.w - t, rect.y, t, rect.h}, color);
}

void Paint::ring(const SDL_FRect& rect, SDL_Color top_left, SDL_Color bottom_right) {
  // Top and left first; the bottom and right edges then own the corners.
  fill(SDL_FRect{rect.x, rect.y, rect.w, 1.0f}, top_left);
  fill(SDL_FRect{rect.x, rect.y, 1.0f, rect.h}, top_left);
  fill(SDL_FRect{rect.x, rect.y + rect.h - 1.0f, rect.w, 1.0f}, bottom_right);
  fill(SDL_FRect{rect.x + rect.w - 1.0f, rect.y, 1.0f, rect.h}, bottom_right);
}

void Paint::texture(SDL_Texture* texture, const SDL_FRect& destination) {
  if (texture == nullptr) return;
  SDL_RenderTexture(renderer_, texture, nullptr, &destination);
  ++draw_calls_;
}

void Paint::texture(SDL_Texture* texture, const SDL_FRect& destination, const SDL_FRect& source) {
  if (texture == nullptr) return;
  SDL_RenderTexture(renderer_, texture, &source, &destination);
  ++draw_calls_;
}

void Paint::geometry(const SDL_Vertex* vertices, int count) {
  if (vertices == nullptr || count <= 0) return;
  SDL_RenderGeometry(renderer_, nullptr, vertices, count, nullptr, 0);
  ++draw_calls_;
}

void Paint::geometry(SDL_Texture* texture, const SDL_Vertex* vertices, int count) {
  if (texture == nullptr || vertices == nullptr || count <= 0) return;
  SDL_RenderGeometry(renderer_, texture, vertices, count, nullptr, 0);
  ++draw_calls_;
}

void Paint::debug_text(float x, float y, float scale, SDL_Color color, std::string_view text) {
  const std::string copy(text);
  SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
  SDL_SetRenderScale(renderer_, scale, scale);
  SDL_RenderDebugText(renderer_, x / scale, y / scale, copy.c_str());
  SDL_SetRenderScale(renderer_, 1.0f, 1.0f);
  ++draw_calls_;
}

}  // namespace harker::app
