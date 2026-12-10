// Where every control of a page is. One rectangle per control, in the order
// the page lists its controls: the same rectangle is drawn and hit, so the
// two cannot drift apart.
#pragma once

#include <vector>

#include "app/menu/state.hpp"

namespace harker::app::menu {

struct Layout {
  std::vector<SDL_FRect> rects;
};

// The controls of what is on screen: the note over a page when one is up,
// the page itself otherwise.
Layout build_layout(const MenuState& state);

// How many pages of disks the library has; one, even with no disks.
int library_pages(const MenuState& state);
// The track of a slider of the options page: where its thumb travels.
SDL_FRect slider_track(const MenuState& state, int slider);
// The block of the note that lies over a page.
SDL_FRect message_rect(const MenuState& state);

}  // namespace harker::app::menu
