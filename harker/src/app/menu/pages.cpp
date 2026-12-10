#include "app/menu/pages.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app/menu/layout.hpp"

namespace harker::app::menu {
namespace {

// How long a first press on Delete keeps the button armed.
constexpr std::int64_t kDeleteArmNs = 3'000'000'000;

// The selected block breaks into pieces; what the control does waits until
// they are gone. The chime goes with the break.
void start_break(MenuState& state, int control, std::int64_t now_ns) {
  // The selected item is drawn half again as large: its block is 42 pixels
  // high and 26 cells wide.
  const SDL_FRect rect = {42.0f, 224.0f + static_cast<float>(control) * 56.0f - 7.0f, 364.0f, 42.0f};
  state.fracture.start(rect, rect.h, now_ns, ui::Fracture::kMenuDurationNs, 6, 150.0f, 1700.0f);
  state.pending = control;
  state.chime = true;
}

void set_slider(MenuState& state, int slider, float value) {
  Slider& s = state.sliders[static_cast<std::size_t>(slider)];
  float clamped = std::clamp(value, s.min, s.max);
  // The speed has one decimal: it is shown and saved as 1.2, not 1.2000001.
  if (s.kind == SliderKind::Speed) clamped = std::round(clamped * 10.0f) / 10.0f;
  if (clamped == s.value) return;
  s.value = clamped;
  store_settings(state);
}

}  // namespace

int control_count(Page page) {
  switch (page) {
    case Page::Main: return main_page::Count;
    case Page::Options: return options_page::Count;
    case Page::Library: return library_page::Count;
    case Page::Keys: return keys_page::Count;
    case Page::Loading: return loading_page::Count;
  }
  return 0;
}

std::string_view label(const MenuState& state, int control) {
  const text::Strings& t = *state.strings;
  switch (state.page) {
    case Page::Main:
      switch (control) {
        case main_page::Play: return t.item_play;
        case main_page::Options: return t.item_options;
        case main_page::Library: return t.item_library;
        case main_page::Quit: return t.item_quit;
        default: return {};
      }
    case Page::Options:
      if (control >= options_page::Slider0 && control <= options_page::Slider4) {
        return t.slider_labels[control - options_page::Slider0];
      }
      switch (control) {
        case options_page::Fullscreen: return t.fullscreen;
        case options_page::ShowFps: return t.show_fps;
        case options_page::NotesNormal: return t.notes_normal;
        case options_page::NotesHidden: return t.notes_hidden;
        case options_page::English: return t.language_english;
        case options_page::Chinese: return t.language_chinese;
        case options_page::KeyBindings: return t.button_key_bindings;
        case options_page::Restore: return t.button_restore;
        case options_page::Calibrate: return t.button_calibrate;
        case options_page::Back: return t.back;
        default: return {};
      }
    case Page::Library:
      if (control >= library_page::Row0 && control < library_page::Row0 + kLibraryRows) {
        const int index = state.disk_page * kLibraryRows + (control - library_page::Row0);
        if (index >= static_cast<int>(state.disks.size())) return {};
        return state.disks[static_cast<std::size_t>(index)].name;
      }
      switch (control) {
        case library_page::Play: return t.item_play;
        case library_page::Import: return t.disk_import;
        case library_page::Prev: return t.disk_prev;
        case library_page::Next: return t.disk_next;
        case library_page::Erase: return t.disk_erase;
        case library_page::Delete: return t.disk_delete;
        case library_page::Back: return t.back;
        default: return {};
      }
    case Page::Keys:
      return control == keys_page::Back ? std::string_view(t.back) : std::string_view();
    case Page::Loading:
      return state.error ? t.download_back : t.download_cancel;
  }
  return {};
}

std::string value_text(const MenuState& state, int slider) {
  const Slider& s = state.sliders[static_cast<std::size_t>(slider)];
  char text[32];
  switch (s.kind) {
    case SliderKind::Percent:
      std::snprintf(text, sizeof(text), "%d %%", static_cast<int>(s.value));
      break;
    case SliderKind::Speed:
      std::snprintf(text, sizeof(text), "%.1f x", static_cast<double>(s.value));
      break;
    case SliderKind::Offset:
      std::snprintf(text, sizeof(text), "%+d ms", static_cast<int>(s.value));
      break;
  }
  return text;
}

std::string key_for_lane(const MenuState& state, int lane) {
  for (const platform::Keymap::Binding& binding : state.keymap.bindings) {
    if (binding.lane == lane) return binding.key;
  }
  return "-";
}

void finish(MenuState& state, int control) {
  if (state.page != Page::Main) return;
  switch (control) {
    case main_page::Play: state.load = true; break;
    case main_page::Options: enter(state, Page::Options); break;
    case main_page::Library: enter(state, Page::Library); break;
    case main_page::Quit: state.quit = true; break;
    default: break;
  }
}

void activate(MenuState& state, int control, std::int64_t now_ns) {
  if (state.message_open) {
    state.message_open = false;
    state.input = ui::Input{};
    return;
  }
  switch (state.page) {
    case Page::Main:
      state.selected = control;
      // Nothing in the drive: say so. The program has nothing to load.
      if (control == main_page::Play && selected_disk(state) == nullptr) {
        show_message(state, state.strings->drive_empty_line1, state.strings->drive_empty_line2);
        return;
      }
      start_break(state, control, now_ns);
      break;

    case Page::Options:
      switch (control) {
        case options_page::Fullscreen:
          state.fullscreen = !state.fullscreen;
          store_settings(state);
          break;
        case options_page::ShowFps:
          state.show_fps = !state.show_fps;
          store_settings(state);
          break;
        case options_page::NotesNormal:
        case options_page::NotesHidden:
          state.notes = control - options_page::NotesNormal;
          store_settings(state);
          break;
        case options_page::English:
        case options_page::Chinese:
          set_language(state, control - options_page::English);
          store_settings(state);
          break;
        case options_page::KeyBindings:
          enter(state, Page::Keys);
          break;
        case options_page::Restore:
          reset_options(state);
          store_settings(state);
          break;
        case options_page::Calibrate:
          show_message(state, state.strings->message_line1, state.strings->message_line2);
          break;
        case options_page::Back:
          enter(state, Page::Main);
          break;
        default: break;  // a slider is dragged or stepped, not pressed
      }
      break;

    case Page::Library: {
      if (control >= library_page::Row0 && control < library_page::Row0 + kLibraryRows) {
        const int index = state.disk_page * kLibraryRows + (control - library_page::Row0);
        if (index < static_cast<int>(state.disks.size())) {
          state.disk_selected = index;
          state.delete_armed_until = 0;
          state.status.clear();
        }
        break;
      }
      const Disk* chosen = selected_disk(state);
      switch (control) {
        case library_page::Play:
          // Play the chosen disk straight from the library; nothing in the
          // drive is the same note the main menu shows.
          if (chosen == nullptr) {
            show_message(state, state.strings->drive_empty_line1, state.strings->drive_empty_line2);
          } else {
            state.load = true;
          }
          break;
        case library_page::Import:
          // The program opens a file dialog; the menu only says that the
          // player asked for it.
          state.import_requested = true;
          break;
        case library_page::Prev:
          state.disk_page = std::max(0, state.disk_page - 1);
          break;
        case library_page::Next:
          state.disk_page = std::min(library_pages(state) - 1, state.disk_page + 1);
          break;
        case library_page::Erase:
          if (chosen != nullptr && chosen->has_chart) {
            std::string error;
            if (!extract_audio(*chosen, &error)) state.status = error;
            refresh_disks(state);
          }
          break;
        case library_page::Delete:
          if (chosen == nullptr) break;
          // Two presses: the first arms the button, and it lapses after a
          // few seconds.
          if (now_ns < state.delete_armed_until) {
            std::string error;
            if (!remove_disk(*chosen, &error)) state.status = error;
            state.delete_armed_until = 0;
            refresh_disks(state);
          } else {
            state.delete_armed_until = now_ns + kDeleteArmNs;
          }
          break;
        case library_page::Back:
          enter(state, Page::Main);
          break;
        default: break;
      }
      break;
    }

    case Page::Keys:
      if (control >= keys_page::Cap0 && control < keys_page::Cap0 + kGameLanes) {
        state.listening = control - keys_page::Cap0;
        state.status.clear();
      } else if (control == keys_page::Back) {
        enter(state, Page::Options);
      }
      break;

    case Page::Loading:
      // The program decides what cancelling means: stopping the work, or
      // closing the page that says why it failed.
      state.cancel = true;
      break;
  }
}

void drag_slider(MenuState& state, int control, float x) {
  if (state.page != Page::Options || control < options_page::Slider0 ||
      control > options_page::Slider4) {
    return;
  }
  const int index = control - options_page::Slider0;
  const SDL_FRect track = slider_track(state, index);
  const Slider& s = state.sliders[static_cast<std::size_t>(index)];
  const float fraction = std::clamp((x - track.x) / track.w, 0.0f, 1.0f);
  set_slider(state, index, s.min + (s.max - s.min) * fraction);
}

void adjust_slider(MenuState& state, int slider, int steps) {
  const Slider& s = state.sliders[static_cast<std::size_t>(slider)];
  // Counted from the nearest step, so that a value a drag left between two
  // steps still moves by one.
  const float snapped = std::round(s.value / s.step) * s.step;
  set_slider(state, slider, snapped + static_cast<float>(steps) * s.step);
}

}  // namespace harker::app::menu
