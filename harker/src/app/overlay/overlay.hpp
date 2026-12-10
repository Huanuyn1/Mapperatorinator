// The block that lies over the game screen when the game is paused or over:
// a frame of text, a title, a few lines, and its buttons in a column.
//
// It is modal: while it is up it takes the input, and it says which button
// was pressed. The caller decides what the buttons mean.
#pragma once

#include <string>
#include <vector>

#include "app/font.hpp"
#include "app/screen.hpp"
#include "app/ui/widgets.hpp"
#include "platform/input.hpp"

namespace harker::app {

class Overlay : public Screen {
 public:
  // Takes the theme, the resources and the size of the canvas.
  void init(const Theme& theme, Resources& resources, int width, int height);

  void set_title(std::string title) { title_ = std::move(title); }
  // The lines of text.
  void set_lines(std::vector<std::string> lines) { lines_ = std::move(lines); }
  // The buttons, top to bottom. The first one has the keyboard focus.
  void set_buttons(std::vector<std::string> labels);

  void draw(Frame& frame) override;

  // The index of the button that was pressed, or -1. A key press on the
  // block presses the focused button.
  bool handle_event(const platform::InputEvent& event) override;

  // The button the player pressed, or -1. The program reads it after the
  // event was given to the block and then clears it.
  int pressed_button() const { return pressed_button_; }
  void clear_pressed_button() { pressed_button_ = -1; }

 private:
  // Works out the frame and the rectangles of its buttons.
  void layout();

  int width_ = 1280;
  int height_ = 720;
  const Theme* theme_ = nullptr;
  const Font* font_ = nullptr;  // the monospace face
  std::string title_;
  std::vector<std::string> lines_;
  std::vector<std::string> buttons_;
  int block_col_ = 0;
  int block_row_ = 0;
  int block_rows_ = 0;
  std::vector<SDL_FRect> rects_;  // one per button
  ui::Input input_;
  // Where the focus is, as a number that glides after the focused button.
  float focus_pos_ = 0.0f;
  std::int64_t last_draw_ns_ = 0;
  int pressed_button_ = -1;
};

}  // namespace harker::app
