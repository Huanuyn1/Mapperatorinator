#include "app/ui/term.hpp"

#include <algorithm>

namespace harker::app::ui {
namespace {

// A character outside ASCII is a wide glyph: two cells.
bool is_wide(char byte) { return static_cast<unsigned char>(byte) >= 0x80; }

// The first character of `text` and how many bytes it is.
std::string_view take(std::string_view& text) {
  std::size_t bytes = 1;
  if (!text.empty() && is_wide(text[0])) {
    const unsigned char lead = static_cast<unsigned char>(text[0]);
    bytes = (lead & 0xE0) == 0xC0 ? 2 : (lead & 0xF0) == 0xE0 ? 3 : 4;
    bytes = std::min(bytes, text.size());
  }
  const std::string_view glyph = text.substr(0, bytes);
  text.remove_prefix(bytes);
  return glyph;
}

}  // namespace

float cell_width(const Font& font, float scale) { return font.advance() * scale; }

float cell_height(const Font& font, float scale) { return font.height() * scale; }

int cells_of(std::string_view text) {
  int cells = 0;
  while (!text.empty()) cells += is_wide(take(text)[0]) ? 2 : 1;
  return cells;
}

std::string clip(std::string_view text, int cells) {
  std::string out;
  int left = cells;
  while (!text.empty() && left > 0) {
    const std::string_view glyph = take(text);
    const int width = is_wide(glyph[0]) ? 2 : 1;
    if (width > left) break;
    out.append(glyph);
    left -= width;
  }
  return out;
}

std::string repeat(std::string_view glyph, int count) {
  std::string out;
  for (int i = 0; i < count; ++i) out += glyph;
  return out;
}

std::string line_of(const std::vector<const char*>& cells) {
  std::string line;
  for (std::size_t col = 0; col < cells.size(); ++col) {
    const char* glyph = cells[col];
    line += glyph;
    if (is_wide(glyph[0])) ++col;
  }
  return line;
}

void Term::clear() {
  blocks_.clear();
  runs_.clear();
}

void Term::put(int col, int row, std::string_view text, SDL_Color color, float size) {
  if (row < 0 || row >= rows_ || col >= cols_) return;
  runs_.push_back(Run{static_cast<float>(col), static_cast<float>(row), size,
                      clip(text, cols_ - col), color});
}

void Term::put_px(float x, float y, std::string_view text, SDL_Color color, float size) {
  runs_.push_back(Run{x / cell_w_, y / cell_h_, size, std::string(text), color});
}

void Term::block_px(float x, float y, float w, float h, SDL_Color from, SDL_Color to) {
  blocks_.push_back(Block{x / cell_w_, y / cell_h_, w / cell_w_, h / cell_h_, 0.0f, 0.0f, false,
                          false, false, from, to});
}

void Term::outline_px(float x, float y, float w, float h, float px, SDL_Color color) {
  block_px(x, y, w, px, color, color);
  block_px(x, y + h - px, w, px, color, color);
  block_px(x, y, px, h, color, color);
  block_px(x + w - px, y, px, h, color, color);
}

void Term::centre(int col, int row, int width, std::string_view text, SDL_Color color) {
  const int cells = std::min(cells_of(text), width);
  put(col + std::max(0, (width - cells) / 2), row, clip(text, width), color);
}

void Term::inverse(int col, int row, int cols, SDL_Color color) {
  gradient(col, row, cols, color, color);
}

void Term::gradient(int col, int row, int cols, SDL_Color from, SDL_Color to) {
  if (row < 0 || row >= rows_) return;
  const int first = std::max(col, 0);
  const int last = std::min(col + cols, cols_);
  if (last > first) {
    blocks_.push_back(Block{static_cast<float>(first), static_cast<float>(row),
                            static_cast<float>(last - first), 1.0f, 0.0f, 0.0f, false, false, false,
                            from, to});
  }
}

void Term::frame(int col, int row, int cols, int rows, SDL_Color color) {
  if (cols < 2 || rows < 2) return;
  const int inner = (cols - 2) / 2;  // wide glyphs: two cells each
  put(col, row, "┌" + repeat("─", inner) + "┐", color);
  for (int r = 1; r + 1 < rows; ++r) {
    put(col, row + r, "│", color);
    put(col + cols - 2, row + r, "│", color);
  }
  put(col, row + rows - 1, "└" + repeat("─", inner) + "┘", color);
}

void Term::bar(int col, int row, int cols, float fraction, SDL_Color on, SDL_Color off) {
  // Blocks are wide glyphs: two cells each.
  const int cells = cols / 2;
  const int full =
      static_cast<int>(static_cast<float>(cells) * std::clamp(fraction, 0.0f, 1.0f) + 0.5f);
  put(col, row, repeat("█", full), on);
  put(col + full * 2, row, repeat("░", cells - full), off);
}

void Term::block(int col, int row, int cols, int rows, SDL_Color color) {
  blocks_.push_back(Block{static_cast<float>(col), static_cast<float>(row), static_cast<float>(cols),
                          static_cast<float>(rows), 0.0f, 0.0f, false, false, false, color, color});
}

void Term::outline(int col, int row, int cols, int rows, float px, SDL_Color color) {
  const float c = static_cast<float>(col);
  const float r = static_cast<float>(row);
  const float w = static_cast<float>(cols);
  const float h = static_cast<float>(rows);
  // Top and bottom edges; left and right edges.
  blocks_.push_back(Block{c, r, w, h, 0.0f, px, false, false, false, color, color});
  blocks_.push_back(Block{c, r, w, h, 0.0f, px, false, true, false, color, color});
  blocks_.push_back(Block{c, r, w, h, px, 0.0f, false, false, false, color, color});
  blocks_.push_back(Block{c, r, w, h, px, 0.0f, true, false, false, color, color});
}

void Term::rule(int col, int row, int cols, float px, SDL_Color color) {
  blocks_.push_back(Block{static_cast<float>(col), static_cast<float>(row), static_cast<float>(cols),
                          1.0f, 0.0f, px, false, false, false, color, color});
}

void Term::track(int col, int row, int cols, float fraction, float px, SDL_Color from,
                 SDL_Color to, SDL_Color off) {
  const float filled = static_cast<float>(cols) * std::clamp(fraction, 0.0f, 1.0f);
  blocks_.push_back(Block{static_cast<float>(col), static_cast<float>(row), filled, 1.0f, 0.0f, px,
                          false, false, true, from, to});
  blocks_.push_back(Block{static_cast<float>(col) + filled, static_cast<float>(row),
                          static_cast<float>(cols) - filled, 1.0f, 0.0f, px, false, false, true,
                          off, off});
}

void Term::panel(int col, int row, int cols, int rows, SDL_Color fill, SDL_Color border,
                 SDL_Color accent) {
  block(col, row, cols, rows, fill);
  outline(col, row, cols, rows, 2.0f, border);
  rule(col, row, 4, 2.0f, accent);
}

void Term::box(int col, int row, float px_w, float px_h, SDL_Color fill, float border_px,
               SDL_Color border) {
  const float cw = cell_w_ > 0.0f ? cell_w_ : 14.0f;
  const float ch = cell_h_ > 0.0f ? cell_h_ : 28.0f;
  const float c = static_cast<float>(col) + (cw - px_w) / (2.0f * cw);
  const float r = static_cast<float>(row) + (ch - px_h) / (2.0f * ch);
  const float w = px_w / cw;
  const float h = px_h / ch;
  if (fill.a > 0) blocks_.push_back(Block{c, r, w, h, 0.0f, 0.0f, false, false, false, fill, fill});
  if (border_px <= 0.0f) return;
  blocks_.push_back(Block{c, r, w, h, 0.0f, border_px, false, false, false, border, border});
  blocks_.push_back(Block{c, r, w, h, 0.0f, border_px, false, true, false, border, border});
  blocks_.push_back(Block{c, r, w, h, border_px, 0.0f, false, false, false, border, border});
  blocks_.push_back(Block{c, r, w, h, border_px, 0.0f, true, false, false, border, border});
}

void Term::draw(Paint& paint, const Font& font, float x, float y, float scale) const {
  const float cw = cell_width(font, scale);
  const float ch = cell_height(font, scale);
  std::vector<SDL_Vertex> blocks;
  for (const Block& block : blocks_) {
    const float full_w = block.cols * cw;
    const float full_h = block.rows * ch;
    const float w = block.px_w > 0.0f ? block.px_w : full_w;
    const float h = block.px_h > 0.0f ? block.px_h : full_h;
    const float x0 = x + block.col * cw + (block.right ? full_w - w : 0.0f);
    const float y0 = y + block.row * ch +
                     (block.bottom ? full_h - h : block.middle ? (full_h - h) / 2.0f : 0.0f);
    // The same quad turned on its side: the colour goes from the left edge
    // to the right one.
    Paint::append_quad(blocks, geometry::Vec2{x0, y0 + h}, geometry::Vec2{x0, y0},
                       geometry::Vec2{x0 + w, y0}, geometry::Vec2{x0 + w, y0 + h}, block.from,
                       block.to);
  }
  paint.geometry(blocks.data(), static_cast<int>(blocks.size()));
  for (const Run& run : runs_) {
    font.draw(paint, x + run.col * cw, y + run.row * ch, run.text, run.color, scale * run.size);
  }
}

void draw_backdrop(Paint& paint, const Font& font, const Theme::Color::Term& tc, int cols, int rows,
                   float scale, float width, float height) {
  const float cw = cell_width(font, scale);
  const float ch = cell_height(font, scale);
  // A grid of faint lines, and a warm glow in one corner and a cool one in
  // the other.
  std::vector<SDL_Vertex> shapes;
  for (int col = 0; col <= cols; col += 4) {
    Paint::append_line(shapes, geometry::Vec2{static_cast<float>(col) * cw, 0.0f},
                       geometry::Vec2{static_cast<float>(col) * cw, height}, 1.0f, tc.grid);
  }
  for (int row = 0; row <= rows; row += 2) {
    Paint::append_line(shapes, geometry::Vec2{0.0f, static_cast<float>(row) * ch},
                       geometry::Vec2{width, static_cast<float>(row) * ch}, 1.0f, tc.grid);
  }
  paint.geometry(shapes.data(), static_cast<int>(shapes.size()));
}

Backdrop::~Backdrop() {
  if (tex_ != nullptr) SDL_DestroyTexture(tex_);
}

SDL_Texture* Backdrop::texture(Paint& paint, const Font& font, const Theme::Color::Term& tc,
                               int cols, int rows, float scale, int width, int height) {
  if (tex_ != nullptr && width_ == width && height_ == height) return tex_;
  if (tex_ != nullptr) SDL_DestroyTexture(tex_);
  tex_ = paint.create_target(width, height);
  if (tex_ == nullptr) return nullptr;
  paint.set_target(tex_);
  // The target's pixels start as garbage; the backdrop is transparent over
  // the screen's own clear, so clear to nothing before drawing the grid and
  // the glows.
  paint.clear(SDL_Color{0, 0, 0, 0});
  draw_backdrop(paint, font, tc, cols, rows, scale, static_cast<float>(width),
                static_cast<float>(height));
  paint.set_target(nullptr);
  width_ = width;
  height_ = height;
  return tex_;
}

}  // namespace harker::app::ui
