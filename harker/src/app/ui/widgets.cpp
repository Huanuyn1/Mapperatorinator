#include "app/ui/widgets.hpp"

#include <cstddef>

namespace harker::app::ui {

bool contains(const SDL_FRect& rect, float x, float y) {
  return x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h;
}

int control_at(const std::vector<SDL_FRect>& rects, float x, float y) {
  for (std::size_t i = 0; i < rects.size(); ++i) {
    if (contains(rects[i], x, y)) return static_cast<int>(i);
  }
  return -1;
}

void Input::moved(const std::vector<SDL_FRect>& rects, float x, float y) {
  hover = control_at(rects, x, y);
}

int Input::down(const std::vector<SDL_FRect>& rects, float x, float y) {
  hover = control_at(rects, x, y);
  pressed = hover;
  return pressed;
}

int Input::up(const std::vector<SDL_FRect>& rects, float x, float y) {
  const int under = control_at(rects, x, y);
  const int fired = under >= 0 && under == pressed ? under : -1;
  pressed = -1;
  hover = under;
  return fired;
}

void Input::step(int delta, int count) {
  if (count <= 0) return;
  focus = ((focus + delta) % count + count) % count;
}

}  // namespace harker::app::ui
