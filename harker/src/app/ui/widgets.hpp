// What the pointer and the keyboard are on, among a set of controls: the
// one part of the look that every screen shares.
#pragma once

#include <vector>

#include "app/paint.hpp"

namespace harker::app::ui {

bool contains(const SDL_FRect& rect, float x, float y);
// The index of the first rectangle that holds the point, or -1.
int control_at(const std::vector<SDL_FRect>& rects, float x, float y);

// The input state of a page: which control the pointer is over, which one
// it went down on, and which one the keyboard is on.
struct Input {
  int hover = -1;    // the control under the pointer
  int pressed = -1;  // the control the pointer went down on
  int focus = 0;     // the control the keyboard is on

  // The pointer moved: `hover` follows it.
  void moved(const std::vector<SDL_FRect>& rects, float x, float y);
  // The pointer went down on a control: returns its index, or -1.
  int down(const std::vector<SDL_FRect>& rects, float x, float y);
  // The pointer came up: returns the control it both went down and came up
  // on, or -1.
  int up(const std::vector<SDL_FRect>& rects, float x, float y);
  // The keyboard moved by `delta` controls among `count`, round and round.
  void step(int delta, int count);
};

}  // namespace harker::app::ui
