// The startup menu: five pages that each fill the picture (the main menu,
// the options, the library of floppy disks, the key bindings, and the one
// that says what is being loaded or made).
//
// The menu does not know what the game is. It says what the player meant
// ("play this", "the keys changed", "the options changed") and the program
// decides what happens. Everything the menu changes is written to the
// configuration file at once.
#pragma once

#include <string>

#include "app/config.hpp"
#include "app/library.hpp"
#include "app/resources.hpp"
#include "app/screen.hpp"
#include "app/menu/state.hpp"
#include "platform/input.hpp"

namespace harker::app {

class Menu : public Screen {
 public:
  Menu() = default;

  // Takes the theme, the resources and the size of the canvas. `config` is
  // the loaded configuration: the menu starts from it and writes its changes
  // back into it and into `config_path`.
  void init(const Theme& theme, Resources& resources, Paint& paint, int width, int height,
            Config* config, const std::string& config_path);

  // Feeds one input event. A key acts when it goes down; a pointer press and
  // release act on the control under it; motion moves the hover and drags a
  // slider. While a block is breaking the menu takes nothing.
  bool handle_event(const platform::InputEvent& event) override;
  void draw(Frame& frame) override;

  // The window lost or regained focus.
  void set_app_focused(bool focused) { app_focused_ = focused; }

  bool quit_requested() const { return state_.quit; }

  // The chosen disk, or null when none is. The rack is read again with
  // refresh_disks() when a file was made or removed.
  const Disk* selected_disk() const { return menu::selected_disk(state_); }
  void refresh_disks() { menu::refresh_disks(state_); }

  // The player chose to play: the program loads what is in the drive, or
  // makes a chart for it. The chime goes with the break of the block.
  bool load_requested() const { return state_.load; }
  void clear_load_requested() { state_.load = false; }

  // The player asked to pick a file outside the music directory. The program
  // opens a file dialog; the menu only reports the request.
  bool import_requested() const { return state_.import_requested; }
  void clear_import_requested() { state_.import_requested = false; }
  bool chime_requested() const { return state_.chime; }
  void clear_chime_requested() { state_.chime = false; }

  // The page that says what is being loaded or made. It takes every input
  // until it is closed.
  void show_download(const std::string& name, bool generating);
  // `fraction` is how far the work has got, 0 to 1; a negative number means
  // that it cannot be told, and the bar only shows that something is going on.
  void set_download_progress(double fraction, const std::string& stage);
  void show_download_error(const std::string& message);
  void close_download();
  bool cancel_requested() const { return state_.cancel; }
  void clear_cancel_requested() { state_.cancel = false; }

  // The options were changed since this was last asked. The program then
  // reads them out of the configuration and puts them into the picture.
  bool settings_changed() const { return state_.settings_changed; }
  void clear_settings_changed() { state_.settings_changed = false; }

  // The key bindings. A change raises keymap_changed(); the program then
  // checks the new binding and either takes it over with accept_keymap() or
  // hands the old one back with refuse_keymap(). Nothing is written to the
  // configuration file before that, so a binding the platform does not know
  // never reaches the file.
  const platform::Keymap& keymap() const { return state_.keymap; }
  bool keymap_changed() const { return state_.keymap_changed; }
  void accept_keymap();
  void refuse_keymap(const std::string& reason);

 private:
  menu::MenuState state_;
  bool app_focused_ = true;
};

}  // namespace harker::app
