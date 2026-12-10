#pragma once

#include <cstdint>

#include "app/paint.hpp"
#include "app/resources.hpp"
#include "app/theme.hpp"
#include "platform/input.hpp"

namespace harker::app {

// What a screen is given when it draws.
struct Frame {
  Paint& paint;
  const Theme& theme;
  Resources& resources;
  // The clock of the program, in nanoseconds.
  std::int64_t now_ns = 0;
  // The size of the canvas, in logical pixels.
  int width = 1280;
  int height = 720;
};

// One screen of the program: the startup menu, the playfield, a window that
// lies over it.
//
// The screens do not own a renderer and do not load anything. They are given
// the frame to draw in, and they draw with the theme's colours and the
// resources' fonts.
class Screen {
 public:
  virtual ~Screen() = default;

  // Draws the screen. The base screen draws first; the windows over it draw
  // afterwards.
  virtual void draw(Frame& frame) = 0;

  // Feeds one input event. Returns true when the event was used.
  virtual bool handle_event(const platform::InputEvent& /*event*/) { return false; }
};

}  // namespace harker::app
