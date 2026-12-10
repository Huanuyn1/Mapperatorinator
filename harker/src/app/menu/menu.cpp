#include "app/menu/menu.hpp"

#include "app/menu/draw.hpp"
#include "app/menu/layout.hpp"
#include "app/menu/pages.hpp"
#include "platform/host_time.hpp"

namespace harker::app {

void Menu::init(const Theme& theme, Resources& resources, Paint& paint, int width, int height,
                Config* config, const std::string& config_path) {
  // The screens draw with the frame's own paint and resources; the menu
  // keeps nothing of them.
  (void)resources;
  (void)paint;
  state_.theme = &theme;
  state_.width = width;
  state_.height = height;
  state_.config = config;
  state_.config_path = config_path;
  state_.boot_start_ns = platform::host_now_ns();
  menu::apply_settings(state_);
  menu::refresh_disks(state_);
}

bool Menu::handle_event(const platform::InputEvent& event) {
  using platform::InputEvent;
  // A block that is breaking takes nothing: a quarter of a second of lock.
  if (state_.pending >= 0) return true;
  const std::int64_t now = platform::host_now_ns();
  const menu::Layout layout = menu::build_layout(state_);

  if (event.source == InputEvent::Source::Keyboard) {
    if (!event.down) return true;
    return menu::key_down(state_, event.key, now);
  }
  if (event.motion) {
    state_.input.moved(layout.rects, event.x, event.y);
    // A slider follows the pointer for as long as the press that began on
    // it lasts.
    if (state_.input.pressed >= 0) menu::drag_slider(state_, state_.input.pressed, event.x);
    return true;
  }
  if (event.down) {
    state_.input.down(layout.rects, event.x, event.y);
    return true;
  }
  // A press counts when it began and ended on the same control.
  const int control = state_.input.up(layout.rects, event.x, event.y);
  if (control < 0) return true;
  state_.input.focus = control;
  menu::activate(state_, control, now);
  return true;
}

void Menu::draw(Frame& frame) {
  // What a break was waiting for happens here, on the first frame after it.
  menu::tick(state_, frame.now_ns);
  menu::draw_menu(frame, state_);
}

void Menu::show_download(const std::string& name, bool generating) {
  state_.before_loading = state_.page;
  state_.page = menu::Page::Loading;
  state_.name = name;
  state_.generating = generating;
  state_.error = false;
  state_.fraction = -1.0;
  state_.stage.clear();
  state_.message_open = false;
  state_.pending = -1;
  state_.input = ui::Input{};
}

void Menu::set_download_progress(double fraction, const std::string& stage) {
  state_.fraction = fraction;
  state_.stage = stage;
}

void Menu::show_download_error(const std::string& message) {
  state_.error = true;
  state_.stage = message;
  state_.fraction = -1.0;
}

void Menu::close_download() {
  if (state_.page != menu::Page::Loading) return;
  state_.page = state_.before_loading;
  state_.input = ui::Input{};
  if (state_.page == menu::Page::Main) state_.input.focus = state_.selected;
}

void Menu::accept_keymap() {
  if (state_.config == nullptr) return;
  state_.config->keymap = state_.keymap;
  state_.keymap_changed = false;
  menu::save(state_);
}

void Menu::refuse_keymap(const std::string& reason) {
  // Back to the bindings that are in force, and why.
  if (state_.config != nullptr) state_.keymap = state_.config->keymap;
  state_.keymap_changed = false;
  state_.status = reason;
}

}  // namespace harker::app
