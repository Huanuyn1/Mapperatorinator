// What each page of the menu holds: its controls, what they are called and
// what they do. The state machine that is the same for every page (which
// page is up, what the pointer and the keyboard are on, the break) is in
// state.hpp; where the controls are is in layout.hpp; how they look is in
// draw.hpp.
#pragma once

#include <SDL3/SDL.h>

#include <string>
#include <string_view>

#include "app/menu/state.hpp"

namespace harker::app::menu {

// The controls of each page, in the order they are laid out, which is also
// the order the keyboard walks them.
namespace main_page {
enum { Play, Options, Library, Quit, Count };
}
namespace options_page {
enum {
  Slider0,
  Slider1,
  Slider2,
  Slider3,
  Slider4,
  Fullscreen,
  ShowFps,
  NotesNormal,
  NotesHidden,
  English,
  Chinese,
  KeyBindings,
  Restore,
  Calibrate,
  Back,
  Count
};
}
namespace library_page {
enum {
  Row0, Row1, Row2, Row3, Row4, Row5, Row6, Row7,
  Play, Import, Prev, Next, Erase, Delete, Back, Count
};
}
namespace keys_page {
enum { Cap0, Cap1, Cap2, Cap3, Back, Count };
}
namespace loading_page {
enum { Cancel, Count };
}
namespace message_box {
enum { Ok, Count };
}

// How many disks one page of the library shows.
inline constexpr int kLibraryRows = 8;

// How many controls the page has.
int control_count(Page page);
// The label of a control, or an empty string when it has none.
std::string_view label(const MenuState& state, int control);
// The value of a slider as it is shown.
std::string value_text(const MenuState& state, int slider);
// The key bound to a lane, or "-" when it has none.
std::string key_for_lane(const MenuState& state, int lane);

// A control was activated: by a press that began and ended on it, or by the
// keyboard. `now_ns` is the program's clock.
void activate(MenuState& state, int control, std::int64_t now_ns);
// What a break was waiting for, once it is over.
void finish(MenuState& state, int control);
// A slider was dragged to `x`.
void drag_slider(MenuState& state, int control, float x);
// A slider was moved `steps` steps with the keyboard.
void adjust_slider(MenuState& state, int slider, int steps);
// A key went down. True when the menu used it.
bool key_down(MenuState& state, SDL_Keycode key, std::int64_t now_ns);

}  // namespace harker::app::menu
