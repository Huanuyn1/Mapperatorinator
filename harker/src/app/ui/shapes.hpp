// The shapes the screens are made of: solid blocks, hard edges, nothing else.
//
// Every function appends to a batch of vertices, so that a screen can draw a
// whole layer with one call. The mathematics is in app/geometry.hpp; this
// only names the shapes the picture uses.
#pragma once

#include <vector>

#include "app/geometry.hpp"
#include "app/paint.hpp"

namespace harker::app::ui {

// A solid rectangle.
void rect(std::vector<SDL_Vertex>& out, float x, float y, float w, float h, SDL_Color color);
// A rule from (x0, y) to (x1, y), `thickness` thick: a divider, a frame's side.
void rule(std::vector<SDL_Vertex>& out, float x0, float y, float x1, SDL_Color color,
          float thickness = 1.0f);
// A block with both ends cut at 45 degrees: the selected item, a button.
void cut_block(std::vector<SDL_Vertex>& out, float x, float y, float w, float h, SDL_Color color);
// A solid triangle that points right: the mark of the selected item.
void marker(std::vector<SDL_Vertex>& out, float x, float y, float size, SDL_Color color);
// A solid triangle that points left: the way back.
void back_marker(std::vector<SDL_Vertex>& out, float x, float y, float size, SDL_Color color);

}  // namespace harker::app::ui
