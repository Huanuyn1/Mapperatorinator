// A screen of text and shapes, laid out on the grid of the monospace face.
//
// The words are runs of characters on that grid; the structure around them
// (panels, rules, bars, buttons, checkboxes) is drawn as blocks and lines.
// A wide glyph (the box-drawing and block characters, a Chinese character)
// takes two cells, as it does in a terminal.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "app/font.hpp"
#include "app/paint.hpp"
#include "app/theme.hpp"

namespace harker::app::ui {

class Term {
 public:
  // `cols` and `rows` are the size of the screen in cells.
  Term(int cols, int rows) : cols_(cols), rows_(rows) {}

  void clear();
  // `text` with its first character in column `col` of row `row`, in
  // `color`. What runs past the right edge is cut.
  void put(int col, int row, std::string_view text, SDL_Color color, float size = 1.0f);
  // The same, centred in the `width` columns that start at `col`.
  void centre(int col, int row, int width, std::string_view text, SDL_Color color);
  // `cols` cells of row `row` lit in `color`. Text put over it afterwards
  // shows in the colour it was put with, which for a selection is the
  // background.
  void inverse(int col, int row, int cols, SDL_Color color);
  // The same block with its colour going from `from` at the left end to `to`
  // at the right end.
  void gradient(int col, int row, int cols, SDL_Color from, SDL_Color to);
  // A frame of box-drawing characters, `cols` by `rows` cells.
  void frame(int col, int row, int cols, int rows, SDL_Color color);
  // A bar of block characters: the first `fraction` of `cols` cells are
  // full blocks, the rest light ones.
  void bar(int col, int row, int cols, float fraction, SDL_Color on, SDL_Color off);

  // A filled block of `cols` by `rows` cells.
  void block(int col, int row, int cols, int rows, SDL_Color color);
  // The outline of the same block, `px` pixels thick.
  void outline(int col, int row, int cols, int rows, float px, SDL_Color color);
  // A line `px` pixels thick along the top of `cols` cells of row `row`.
  void rule(int col, int row, int cols, float px, SDL_Color color);
  // A bar `px` thick in the middle of row `row`: the first `fraction` of
  // `cols` cells goes from `from` to `to`, the rest is `off`.
  void track(int col, int row, int cols, float fraction, float px, SDL_Color from, SDL_Color to,
             SDL_Color off);
  // A panel `cols` by `rows` cells: a filled block, a 2px frame, and a short
  // line of the accent colour at its top left corner.
  void panel(int col, int row, int cols, int rows, SDL_Color fill, SDL_Color border,
             SDL_Color accent);
  // Tells the grid how big a cell is in pixels, for the shapes that are
  // sized in pixels. Without it they are worked out when drawing.
  void set_cells(float cell_w, float cell_h) { cell_w_ = cell_w; cell_h_ = cell_h; }
  // A box `px_w` by `px_h` pixels in the middle of a cell: filled with
  // `fill` (alpha 0 for none) and outlined `border_px` thick in `border`
  // (0 for no outline). A checkbox, a radio.
  void box(int col, int row, float px_w, float px_h, SDL_Color fill, float border_px,
           SDL_Color border);

  // The same, with its top left corner at (x, y) pixels and `size` times
  // the size of a line: what moves and grows when an item is selected.
  void put_px(float x, float y, std::string_view text, SDL_Color color, float size = 1.0f);
  // A block at (x, y) pixels, `w` by `h`, its colour going from `from` to `to`.
  void block_px(float x, float y, float w, float h, SDL_Color from, SDL_Color to);
  // The outline of the same block, `px` thick.
  void outline_px(float x, float y, float w, float h, float px, SDL_Color color);

  // Draws everything with the top-left corner of the grid at (x, y), each
  // cell `scale` times the size of the face.
  void draw(Paint& paint, const Font& font, float x, float y, float scale = 1.0f) const;

 private:
  struct Run {
    float col = 0.0f;
    float row = 0.0f;
    float size = 1.0f;
    std::string text;
    SDL_Color color = {};
  };
  // A block, in cells; `px_w` and `px_h` override its size in pixels, and
  // `right` / `bottom` / `middle` say which end the pixel size is measured
  // from.
  struct Block {
    float col = 0.0f;
    float row = 0.0f;
    float cols = 0.0f;
    float rows = 0.0f;
    float px_w = 0.0f;
    float px_h = 0.0f;
    bool right = false;
    bool bottom = false;
    bool middle = false;
    SDL_Color from = {};
    SDL_Color to = {};
  };
  int cols_ = 0;
  int rows_ = 0;
  float cell_w_ = 0.0f;
  float cell_h_ = 0.0f;
  std::vector<Block> blocks_;
  std::vector<Run> runs_;
};

// How many cells wide and high a character is at `scale`.
float cell_width(const Font& font, float scale = 1.0f);
float cell_height(const Font& font, float scale = 1.0f);
// How many cells `text` takes.
int cells_of(std::string_view text);
// The text that fits in `cells` cells.
std::string clip(std::string_view text, int cells);
// `glyph` `count` times.
std::string repeat(std::string_view glyph, int count);
// A line of text out of cells: a wide glyph takes two cells.
std::string line_of(const std::vector<const char*>& cells);

// The backdrop of a screen: a faint grid and two soft glows.
void draw_backdrop(Paint& paint, const Font& font, const Theme::Color::Term& tc, int cols, int rows,
                   float scale, float width, float height);

// The backdrop does not change while a screen is up, so it is drawn once into
// a texture and blitted every frame instead of being re-triangulated (the two
// glows alone are two large alpha discs). Whoever holds one keeps it alive as
// long as the renderer.
class Backdrop {
 public:
  ~Backdrop();
  // The backdrop texture at `width` by `height`, drawing it once when the size
  // changes. Null when the renderer could not make a target.
  SDL_Texture* texture(Paint& paint, const Font& font, const Theme::Color::Term& tc, int cols,
                       int rows, float scale, int width, int height);

 private:
  SDL_Texture* tex_ = nullptr;
  int width_ = 0;
  int height_ = 0;
};

}  // namespace harker::app::ui
