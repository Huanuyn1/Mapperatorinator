// What the menu is: the page that is up, what is selected on it, and what it
// has to tell the program. Nothing here draws and nothing here knows how the
// controls are laid out.
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "app/config.hpp"
#include "app/library.hpp"
#include "app/menu_text.hpp"
#include "app/theme.hpp"
#include "app/ui/fracture.hpp"
#include "app/ui/term.hpp"
#include "app/ui/widgets.hpp"
#include "platform/keymap.hpp"

namespace harker::app::menu {

enum class Page { Main, Options, Library, Keys, Loading };

enum class SliderKind { Percent, Speed, Offset };

// One of the five settings of the options page.
struct Slider {
  SliderKind kind = SliderKind::Percent;
  float min = 0.0f;
  float max = 100.0f;
  float step = 1.0f;
  float value = 0.0f;
  float initial = 0.0f;
};

inline constexpr int kSliderCount = 5;

struct MenuState {
  int width = 1280;
  int height = 720;
  const Theme* theme = nullptr;
  Page page = Page::Main;
  const text::Strings* strings = &text::kEnglish;

  // The configuration the menu reads and writes.
  Config* config = nullptr;
  std::string config_path;

  // The main menu: the item the keyboard is on.
  int selected = 0;

  // The options.
  std::array<Slider, kSliderCount> sliders = {};
  bool fullscreen = false;
  bool show_fps = true;
  int notes = 0;     // 0 normal, 1 hidden
  int language = 0;  // 0 English, 1 Chinese

  // The library: the files, the page of them that is shown, and the one that
  // is chosen. `delete_armed_until` is when a first press on Delete lapses.
  std::vector<Disk> disks;
  int disk_page = 0;
  int disk_selected = -1;
  std::int64_t delete_armed_until = 0;
  // Why the last thing that was tried on this page failed.
  std::string status;

  // The key bindings: the one being edited, and the lane that waits for a key.
  platform::Keymap keymap;
  int listening = -1;

  // The page that says what is being loaded or made, and the page it came
  // from: when it closes, the menu goes back there (the library for an
  // import, the main menu for a play).
  bool generating = false;
  bool error = false;
  double fraction = -1.0;
  std::string name;
  std::string stage;
  Page before_loading = Page::Main;

  // The note over a page: two lines and a button.
  bool message_open = false;
  std::string message_line1;
  std::string message_line2;

  // What the menu tells the program. It only says what the player meant; the
  // program decides what happens.
  bool quit = false;
  bool load = false;
  bool chime = false;
  bool cancel = false;
  bool settings_changed = false;
  bool keymap_changed = false;
  // The player asked to pick a file outside the music directory (a file
  // dialog). The program opens it; the menu only reports the request.
  bool import_requested = false;

  // The pointer and the keyboard among the controls of the page.
  ui::Input input;

  // The block that is breaking, and the control whose activation waits for
  // it to be gone. While `pending` is set the menu takes no input.
  ui::Fracture fracture;
  int pending = -1;

  // When the menu started: the boot log is shown for a moment after it.
  std::int64_t boot_start_ns = 0;
  // The page that was last drawn, and when it changed: a sweep crosses the
  // screen for a moment after a change. Only the drawing writes these.
  mutable Page shown = Page::Main;
  mutable std::int64_t sweep_at_ns = -1;
  // Where the selection of each page is, as a number that glides after the
  // item that is selected: the items near it make room and grow. Only the
  // drawing writes these.
  mutable float main_sel = 0.0f;
  mutable float options_sel = 0.0f;
  mutable float library_sel = 0.0f;
  mutable float keys_sel = 0.0f;
  mutable std::int64_t last_draw_ns = 0;
  // The static backdrop (grid and glows), drawn once into a texture.
  mutable ui::Backdrop backdrop_;
};

// Goes to a page: nothing of the one before is carried over but the item
// the keyboard was on in the main menu.
void enter(MenuState& state, Page page);
// The options as the program starts with them.
void reset_options(MenuState& state);
// The language of the words on the screen.
void set_language(MenuState& state, int language);
// Starts from what the configuration file says.
void apply_settings(MenuState& state);
// Writes what the menu shows into the configuration and saves the file. Sets
// `settings_changed` when something is different from what it was.
void store_settings(MenuState& state);
// Writes the configuration file. A file that cannot be written is said so.
void save(MenuState& state);
// Reads the music directory again and keeps the chosen file chosen.
void refresh_disks(MenuState& state);
// The chosen disk, or null when none is.
const Disk* selected_disk(const MenuState& state);
// Shows a note over the page.
void show_message(MenuState& state, std::string line1, std::string line2);
// Runs what a break was waiting for, once it is over.
void tick(MenuState& state, std::int64_t now_ns);

}  // namespace harker::app::menu
