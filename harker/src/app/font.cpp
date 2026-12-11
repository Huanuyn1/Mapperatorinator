#include "app/font.hpp"

#include <cstdint>
#include <cstdio>
#include <vector>

namespace harker::app {

Font::~Font() {
  if (texture_ != nullptr) SDL_DestroyTexture(texture_);
}

SDL_Texture* Font::load_atlas(SDL_Renderer* renderer, const std::string& png_path, bool smooth) {
  SDL_Surface* surface = SDL_LoadPNG(png_path.c_str());
  if (surface == nullptr) return nullptr;
  SDL_Texture* texture = load_atlas(renderer, surface, smooth);
  SDL_DestroySurface(surface);
  return texture;
}

SDL_Texture* Font::load_atlas(SDL_Renderer* renderer, SDL_Surface* surface, bool smooth) {
  if (surface == nullptr) return nullptr;
  SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
  if (texture == nullptr) return nullptr;
  // The atlas is white on transparent, so the colour comes from the tint.
  SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
  // A pixel face stays square however far it is scaled; a smoothed one is
  // drawn at a size the window picks, where the bilinear filter keeps the
  // edges of its glyphs clean.
  SDL_SetTextureScaleMode(texture, smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
  return texture;
}

bool Font::load(SDL_Renderer* renderer, const std::string& ascii_png, const AtlasMetrics& metrics,
                SDL_Texture* cjk_texture, const CjkAtlas* cjk, SDL_Texture* cjk_big_texture,
                const CjkAtlas* cjk_big, bool smooth, float cjk_scale) {
  texture_ = load_atlas(renderer, ascii_png, smooth);
  // The metrics only go with a face that is there. Without them the face is
  // the built-in one, and its metrics are its own: a face that measures with
  // one set of numbers and draws with another puts the text in the wrong
  // place.
  metrics_ = texture_ != nullptr ? &metrics : nullptr;
  if (texture_ != nullptr) SDL_GetTextureSize(texture_, &ascii_w_, &ascii_h_);
  if (cjk != nullptr && cjk->cell_w > 0 && cjk_texture != nullptr) {
    cjk_texture_ = cjk_texture;
    cjk_index_ = font_metrics::CjkIndex(*cjk);
    SDL_GetTextureSize(cjk_texture_, &cjk_w_, &cjk_h_);
  }
  if (cjk_big != nullptr && cjk_big->cell_w > 0 && cjk_big_texture != nullptr) {
    cjk_big_texture_ = cjk_big_texture;
    cjk_big_index_ = font_metrics::CjkIndex(*cjk_big);
    SDL_GetTextureSize(cjk_big_texture_, &cjk_big_w_, &cjk_big_h_);
  }
  // What the face measures and draws with: one set of numbers for both.
  face_.ascii = metrics_;
  face_.cjk = cjk_index_.atlas() != nullptr ? &cjk_index_ : nullptr;
  face_.cjk_big = cjk_big_index_.atlas() != nullptr ? &cjk_big_index_ : nullptr;
  face_.cjk_scale = cjk_scale;
  return texture_ != nullptr;
}

float Font::height() const {
  return metrics_ != nullptr ? static_cast<float>(metrics_->cell_h) : 8.0f;
}

float Font::advance() const {
  if (metrics_ == nullptr) return 8.0f;
  return static_cast<float>(metrics_->advance['M' - kAtlasFirst]);
}

float Font::measure(std::string_view text, float scale, float spacing) const {
  return font_metrics::line_width(face_, text, scale, spacing);
}

void Font::draw(Paint& paint, float x, float y, std::string_view text, SDL_Color color,
                float scale, float spacing) const {
  draw(paint, x, y, text, color, color, scale, spacing, 0.0f);
}

void Font::draw(Paint& paint, float x, float y, std::string_view text, SDL_Color top,
                SDL_Color bottom, float scale, float spacing, float slant) const {
  if (metrics_ == nullptr || texture_ == nullptr) {
    // SDL's debug font, scaled the same way the playfield does it. It only
    // has ASCII, and it draws a whole string at once: with letter spacing
    // it is given one byte at a time. It has no gradient and does not lean.
    if (spacing == 0.0f) {
      paint.debug_text(x, y, scale, top, text);
      return;
    }
    const float step = 8.0f * scale * (1.0f + spacing);
    for (const char byte : text) {
      paint.debug_text(x, y, scale, top, std::string_view(&byte, 1));
      x += step;
    }
    return;
  }

  const float cell_w = static_cast<float>(metrics_->cell_w);
  const float cell_h = static_cast<float>(metrics_->cell_h);
  const auto tint_of = [](SDL_Color color) {
    return SDL_FColor{static_cast<float>(color.r) / 255.0f, static_cast<float>(color.g) / 255.0f,
                      static_cast<float>(color.b) / 255.0f, static_cast<float>(color.a) / 255.0f};
  };
  const SDL_FColor tint_top = tint_of(top);
  const SDL_FColor tint_bottom = tint_of(bottom);
  // Every glyph of the string is two triangles in one of three lists, one
  // per atlas, so that a whole line is one call each instead of one call a
  // glyph. Letter spacing only moves the next glyph along.
  std::vector<SDL_Vertex> ascii;
  std::vector<SDL_Vertex> wide;
  std::vector<SDL_Vertex> large;
  ascii.reserve(text.size() * 6);

  while (!text.empty()) {
    const font_metrics::Glyph g =
        font_metrics::glyph(face_, font_metrics::take_code_point(text), scale);
    if (g.atlas == font_metrics::Atlas::None) continue;  // no glyph for it: draw nothing
    // Where the glyph sits in its atlas, the texture it is cut from, and
    // how much larger than its cell it is drawn.
    SDL_FRect source = {};
    float texture_w = 1.0f;
    float texture_h = 1.0f;
    float glyph_h = cell_h;
    float unit = scale;
    std::vector<SDL_Vertex>* out = &ascii;
    if (g.atlas == font_metrics::Atlas::Ascii) {
      if (g.cell < 0) {
        x += g.advance * scale;  // not in the atlas: leave a gap
        continue;
      }
      source = {static_cast<float>(g.cell % kAtlasColumns) * cell_w,
                static_cast<float>(g.cell / kAtlasColumns) * cell_h, g.advance, cell_h};
      texture_w = ascii_w_;
      texture_h = ascii_h_;
    } else {
      // Large text takes its glyphs from the big atlas where it has them:
      // that one is a single bit, so it stays crisp, where the smoothed
      // small one would smear. The big cell is twice the small one.
      const bool big = g.atlas == font_metrics::Atlas::CjkBig;
      const CjkAtlas* atlas = big ? face_.cjk_big->atlas() : face_.cjk->atlas();
      texture_w = big ? cjk_big_w_ : cjk_w_;
      texture_h = big ? cjk_big_h_ : cjk_h_;
      unit = big ? scale / 2.0f : scale * face_.cjk_scale;
      glyph_h = static_cast<float>(atlas->cell_h);
      source = {static_cast<float>(g.cell % atlas->columns) * static_cast<float>(atlas->cell_w),
                static_cast<float>(g.cell / atlas->columns) * static_cast<float>(atlas->cell_h),
                static_cast<float>(atlas->cell_w), static_cast<float>(atlas->cell_h)};
      out = big ? &large : &wide;
    }
    // The glyph's own width at this scale, and the letter spacing after it.
    const float w = g.advance * scale;
    const float h = glyph_h * unit;
    const float u0 = source.x / texture_w;
    const float v0 = source.y / texture_h;
    const float u1 = (source.x + source.w) / texture_w;
    const float v1 = (source.y + source.h) / texture_h;
    // A leaning glyph keeps its foot where it is and moves its head right.
    const float lean = slant * h;
    const SDL_Vertex top_left = {{x + lean, y}, tint_top, {u0, v0}};
    const SDL_Vertex top_right = {{x + w + lean, y}, tint_top, {u1, v0}};
    const SDL_Vertex bottom_right = {{x + w, y + h}, tint_bottom, {u1, v1}};
    const SDL_Vertex bottom_left = {{x, y + h}, tint_bottom, {u0, v1}};
    out->insert(out->end(), {top_left, top_right, bottom_right, top_left, bottom_right, bottom_left});
    x += w * (1.0f + spacing);
  }
  paint.geometry(texture_, ascii.data(), static_cast<int>(ascii.size()));
  paint.geometry(cjk_texture_, wide.data(), static_cast<int>(wide.size()));
  paint.geometry(cjk_big_texture_, large.data(), static_cast<int>(large.size()));
}

}  // namespace harker::app
