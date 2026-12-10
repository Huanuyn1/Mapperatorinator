// How the menu looks: the state and the layout go in, the picture comes out.
// Nothing here changes anything.
#pragma once

#include "app/screen.hpp"
#include "app/menu/state.hpp"

namespace harker::app::menu {

void draw_menu(Frame& frame, const MenuState& state);

}  // namespace harker::app::menu
