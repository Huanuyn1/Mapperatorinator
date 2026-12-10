#include "app/ui/shapes.hpp"

namespace harker::app::ui {

void rect(std::vector<SDL_Vertex>& out, float x, float y, float w, float h, SDL_Color color) {
  Paint::append_rect(out, SDL_FRect{x, y, w, h}, color);
}

void rule(std::vector<SDL_Vertex>& out, float x0, float y, float x1, SDL_Color color,
          float thickness) {
  Paint::append_line(out, geometry::Vec2{x0, y}, geometry::Vec2{x1, y}, thickness, color);
}

void cut_block(std::vector<SDL_Vertex>& out, float x, float y, float w, float h, SDL_Color color) {
  Paint::append_polygon(out, geometry::cut_block(geometry::Vec2{x, y}, w, h, h), color);
}

void marker(std::vector<SDL_Vertex>& out, float x, float y, float size, SDL_Color color) {
  Paint::append_polygon(out, geometry::triangle_right(geometry::Vec2{x, y}, size, size), color);
}

void back_marker(std::vector<SDL_Vertex>& out, float x, float y, float size, SDL_Color color) {
  // The same triangle the other way round: its point is on the left.
  const geometry::Vec2 corners[3] = {
      {x + size, y},
      {x + size, y + size},
      {x, y + size / 2.0f},
  };
  Paint::append_polygon(out, corners, 3, color);
}

}  // namespace harker::app::ui
