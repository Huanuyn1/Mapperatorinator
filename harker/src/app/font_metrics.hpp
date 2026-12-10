// How wide text is, worked out from the baked atlases alone.
//
// This header needs neither SDL nor a window: it takes the plain data of
// font_atlas_data.hpp and answers "which glyph is this, and how wide is the
// line". Font::measure and Font::draw both ask it, so the width a line is
// measured at and the width it is drawn at come from one place and cannot
// drift apart. The app layer's tests link no SDL on purpose, and this is
// what lets them check the numbers.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <unordered_map>

#include "app/font_atlas_data.hpp"

namespace harker::app::font_metrics {

// Decodes the code point at the front of `text` and removes it. A byte that
// is not valid UTF-8 decodes to U+FFFD and is skipped.
inline std::uint32_t take_code_point(std::string_view& text) {
  const unsigned char lead = static_cast<unsigned char>(text.front());
  int extra = 0;
  std::uint32_t code_point = 0;
  if (lead < 0x80) {
    code_point = lead;
  } else if ((lead & 0xE0) == 0xC0) {
    extra = 1;
    code_point = lead & 0x1Fu;
  } else if ((lead & 0xF0) == 0xE0) {
    extra = 2;
    code_point = lead & 0x0Fu;
  } else if ((lead & 0xF8) == 0xF0) {
    extra = 3;
    code_point = lead & 0x07u;
  } else {
    text.remove_prefix(1);
    return 0xFFFD;
  }
  if (text.size() < static_cast<std::size_t>(1 + extra)) {
    text.remove_prefix(1);
    return 0xFFFD;
  }
  for (int i = 1; i <= extra; ++i) {
    const unsigned char next = static_cast<unsigned char>(text[static_cast<std::size_t>(i)]);
    if ((next & 0xC0) != 0x80) {
      text.remove_prefix(1);
      return 0xFFFD;
    }
    code_point = (code_point << 6) | (next & 0x3Fu);
  }
  text.remove_prefix(static_cast<std::size_t>(1 + extra));
  return code_point;
}

// Which glyphs a non-ASCII atlas holds, and the cell of each.
//
// The atlas has thousands of them and a title looks several up on every
// frame, so the table is built once.
class CjkIndex {
 public:
  CjkIndex() = default;
  explicit CjkIndex(const CjkAtlas& atlas) : atlas_(&atlas) {
    std::string_view chars(atlas.chars);
    int index = 0;
    while (!chars.empty()) cells_[take_code_point(chars)] = index++;
  }

  // The atlas the cells are in, or null when there is none.
  const CjkAtlas* atlas() const { return atlas_; }
  // The cell of `code_point`, or -1 when the atlas has no glyph for it.
  int find(std::uint32_t code_point) const {
    const auto found = cells_.find(code_point);
    return found == cells_.end() ? -1 : found->second;
  }

 private:
  const CjkAtlas* atlas_ = nullptr;
  std::unordered_map<std::uint32_t, int> cells_;
};

// From this scale up, text takes its non-ASCII glyphs from the big atlas
// where it has them: that one is a single bit, so it stays crisp, where the
// smoothed small one would smear.
inline constexpr float kLargeTextScale = 1.75f;

// What one face measures and draws with.
struct Face {
  // The ASCII atlas, or null for SDL's built-in 8x8 face.
  const AtlasMetrics* ascii = nullptr;
  // The non-ASCII glyphs, and the same at twice the size for large text.
  const CjkIndex* cjk = nullptr;
  const CjkIndex* cjk_big = nullptr;
  // How much larger than its cell a non-ASCII glyph is drawn: a face whose
  // Latin glyphs are bigger than the cells of the Chinese atlas it is given
  // uses it to bring the two to one size.
  float cjk_scale = 1.0f;
};

// Which atlas a glyph comes from.
enum class Atlas { None, Ascii, Cjk, CjkBig };

// One glyph of a line.
struct Glyph {
  Atlas atlas = Atlas::None;
  // The cell of the glyph in its atlas; -1 for an ASCII character the atlas
  // does not have.
  int cell = -1;
  // The width of the glyph at scale 1. Zero when there is no glyph: nothing
  // is drawn and nothing is taken up.
  float advance = 0.0f;
};

// The glyph `face` draws for `code_point` at `scale`.
inline Glyph glyph(const Face& face, std::uint32_t code_point, float scale) {
  Glyph g;
  if (face.ascii == nullptr) return g;
  if (code_point < 0x80) {
    const int index = static_cast<int>(code_point) - kAtlasFirst;
    if (index < 0 || index >= kAtlasCount) {
      g.atlas = Atlas::Ascii;
      g.advance = 6.0f;  // not in the atlas: a gap
      return g;
    }
    g.atlas = Atlas::Ascii;
    g.cell = index;
    g.advance = static_cast<float>(face.ascii->advance[index]);
    return g;
  }
  if (scale >= kLargeTextScale && face.cjk_big != nullptr) {
    const int cell = face.cjk_big->find(code_point);
    if (cell >= 0) {
      // The big cell is twice the small one.
      g.atlas = Atlas::CjkBig;
      g.cell = cell;
      g.advance = static_cast<float>(face.cjk_big->atlas()->advance) / 2.0f;
      return g;
    }
  }
  if (face.cjk != nullptr) {
    const int cell = face.cjk->find(code_point);
    if (cell >= 0) {
      g.atlas = Atlas::Cjk;
      g.cell = cell;
      g.advance = static_cast<float>(face.cjk->atlas()->advance) * face.cjk_scale;
      return g;
    }
  }
  return g;
}

// The width `text` takes at `scale`. `text` is UTF-8.
//
// `spacing` is letter spacing in ems of each glyph's own advance: a glyph
// is followed by `spacing` times its advance, the last one excepted, so
// that centring a line is not thrown off by a trailing gap. It scales with
// `scale`, like the glyphs do.
inline float line_width(const Face& face, std::string_view text, float scale = 1.0f,
                        float spacing = 0.0f) {
  // The built-in face is not an atlas: every byte is one glyph 8 pixels wide.
  if (face.ascii == nullptr) {
    const float count = static_cast<float>(text.size());
    return count > 0.0f ? 8.0f * scale * (count + spacing * (count - 1.0f)) : 0.0f;
  }
  float width = 0.0f;  // at scale 1
  float previous = 0.0f;
  bool first = true;
  while (!text.empty()) {
    const Glyph g = glyph(face, take_code_point(text), scale);
    // The gap after a glyph is that glyph's own advance times the spacing.
    if (!first) width += spacing * previous;
    width += g.advance;
    previous = g.advance;
    first = false;
  }
  return width * scale;
}

}  // namespace harker::app::font_metrics
