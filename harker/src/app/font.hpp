#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <string>
#include <string_view>

#include "app/font_atlas_data.hpp"
#include "app/font_metrics.hpp"
#include "app/paint.hpp"

namespace harker::app {

// A baked bitmap face.
//
// The atlas is a grid of glyphs, white on transparent, and the colour comes
// from the tint when it is drawn. Without an atlas the face falls back to
// SDL's built-in 8x8 font, which has ASCII only.
//
// The faces belong to the Resources: one atlas is loaded once and every
// screen draws with the same one.
class Font {
 public:
  Font() = default;
  ~Font();
  Font(const Font&) = delete;
  Font& operator=(const Font&) = delete;

  // Loads a glyph atlas: the texture of the white-on-transparent PNG at
  // `png_path`, or null when it is missing or cannot be read. A smoothed
  // atlas is scaled with the bilinear filter; without it the pixels stay
  // square. Whoever gets the texture owns it and has to destroy it.
  static SDL_Texture* load_atlas(SDL_Renderer* renderer, const std::string& png_path,
                                 bool smooth = false);
  // The same, for a PNG that is already decoded: the texture is made from
  // `surface`, which the caller keeps and destroys.
  static SDL_Texture* load_atlas(SDL_Renderer* renderer, SDL_Surface* surface, bool smooth);

  // Loads the ASCII atlas at `ascii_png` (the metrics come from
  // font_atlas_data.hpp); this face owns that texture. `cjk_texture` is the
  // texture of the non-ASCII glyphs described by `cjk`: it belongs to the
  // caller, so that the faces can share one copy of it. Returns false and
  // stays usable (as the debug font) when the ASCII atlas is missing or cannot
  // be read; a missing CJK texture only means the Chinese characters are not
  // there.
  //
  // `cjk_scale` is how much larger than its cell a non-ASCII glyph is drawn,
  // on top of `scale`: a face whose Latin glyphs are bigger than the cells of
  // the Chinese atlas it is given uses it to bring the two to one size.
  bool load(SDL_Renderer* renderer, const std::string& ascii_png, const AtlasMetrics& metrics,
            SDL_Texture* cjk_texture = nullptr, const CjkAtlas* cjk = nullptr,
            SDL_Texture* cjk_big_texture = nullptr, const CjkAtlas* cjk_big = nullptr,
            bool smooth = false, float cjk_scale = 1.0f);

  // The height of a line at scale 1.
  float height() const;
  // The width of one character in a monospace face at scale 1.
  float advance() const;
  // The width `text` takes at `scale`. `text` is UTF-8. `spacing` is letter
  // spacing in ems of each glyph's own advance, added after every glyph but
  // the last; the default draws and measures as before.
  float measure(std::string_view text, float scale = 1.0f, float spacing = 0.0f) const;
  // Draws `text` with its top-left corner at (x, y). `text` is UTF-8. A
  // string costs one drawing call per atlas it uses, however long it is,
  // and letter spacing does not change that.
  void draw(Paint& paint, float x, float y, std::string_view text, SDL_Color color,
            float scale = 1.0f, float spacing = 0.0f) const;
  // The same, with the colour going from `top` at the top of the line to
  // `bottom` at its foot, and every glyph leaning `slant` to the right (0.2
  // is a slope of one in five).
  void draw(Paint& paint, float x, float y, std::string_view text, SDL_Color top, SDL_Color bottom,
            float scale, float spacing, float slant) const;

 private:
  SDL_Texture* texture_ = nullptr;
  const AtlasMetrics* metrics_ = nullptr;
  float ascii_w_ = 1.0f;
  float ascii_h_ = 1.0f;
  // The non-ASCII glyphs: a texture owned by the Resources, and where each
  // code point sits in it. Twice, for the two sizes: the first is smoothed
  // and for text at its own size, the second is one bit and for large text.
  SDL_Texture* cjk_texture_ = nullptr;
  float cjk_w_ = 1.0f;
  float cjk_h_ = 1.0f;
  font_metrics::CjkIndex cjk_index_;
  SDL_Texture* cjk_big_texture_ = nullptr;
  float cjk_big_w_ = 1.0f;
  float cjk_big_h_ = 1.0f;
  font_metrics::CjkIndex cjk_big_index_;
  // What this face measures and draws with: the same numbers for both.
  font_metrics::Face face_;
};

}  // namespace harker::app
