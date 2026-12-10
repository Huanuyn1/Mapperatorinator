#include "app/menu/state.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

#include "app/menu/pages.hpp"

namespace harker::app::menu {
namespace {

struct SliderDefaults {
  SliderKind kind;
  float min;
  float max;
  float step;
  float value;
};

constexpr SliderDefaults kSliderDefaults[kSliderCount] = {
    {SliderKind::Percent, 0.0f, 100.0f, 1.0f, 80.0f},
    {SliderKind::Percent, 0.0f, 100.0f, 1.0f, 100.0f},
    {SliderKind::Percent, 0.0f, 100.0f, 1.0f, 70.0f},
    {SliderKind::Speed, 0.5f, 3.0f, 0.1f, 1.0f},
    {SliderKind::Offset, -100.0f, 100.0f, 1.0f, 0.0f},
};

bool same(const MenuSettings& a, const MenuSettings& b) {
  return a.language == b.language && a.master_volume == b.master_volume &&
         a.music_volume == b.music_volume && a.hit_sound_volume == b.hit_sound_volume &&
         a.scroll_speed == b.scroll_speed && a.offset_ms == b.offset_ms &&
         a.fullscreen == b.fullscreen && a.show_fps == b.show_fps && a.notes == b.notes;
}

}  // namespace

namespace {

bool is_press(SDL_Keycode key) {
  return key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE;
}

std::string lowered(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

int lane_of(const platform::Keymap& keymap, const std::string& key) {
  const std::string wanted = lowered(key);
  for (const platform::Keymap::Binding& binding : keymap.bindings) {
    if (lowered(binding.key) == wanted) return binding.lane;
  }
  return -1;
}

// Binds `key` to `lane`, one key per lane: the key leaves the lane it was
// on, and when that would leave the lane empty the key that was on the new
// lane moves over to it. With no key to move, the lane would be left
// without one, and the binding is refused.
void bind(MenuState& state, int lane, SDL_Keycode key) {
  const char* name = SDL_GetKeyName(key);
  if (name == nullptr || *name == '\0') return;
  const std::string key_name = name;
  state.listening = -1;
  const int old_lane = lane_of(state.keymap, key_name);
  if (old_lane == lane) return;

  const std::string wanted = lowered(key_name);
  const auto on_key = [&](const platform::Keymap::Binding& b) { return lowered(b.key) == wanted; };
  const auto on_lane = [&](int which) {
    return [which](const platform::Keymap::Binding& b) { return b.lane == which; };
  };
  platform::Keymap next = state.keymap;
  next.bindings.erase(std::remove_if(next.bindings.begin(), next.bindings.end(), on_key),
                      next.bindings.end());
  if (old_lane >= 0) {
    const bool left_empty =
        std::none_of(next.bindings.begin(), next.bindings.end(), on_lane(old_lane));
    if (left_empty) {
      const auto donor = std::find_if(next.bindings.begin(), next.bindings.end(), on_lane(lane));
      if (donor == next.bindings.end()) {
        state.status = state.strings->bind_refused;
        return;
      }
      donor->lane = old_lane;
    }
  }
  next.bindings.erase(std::remove_if(next.bindings.begin(), next.bindings.end(), on_lane(lane)),
                      next.bindings.end());
  next.bindings.push_back(platform::Keymap::Binding{key_name, lane});
  state.keymap = std::move(next);
  state.keymap_changed = true;
  state.status.clear();
}

}  // namespace

void enter(MenuState& state, Page page) {
  state.page = page;
  state.input = ui::Input{};
  state.status.clear();
  state.listening = -1;
  if (page == Page::Main) state.input.focus = state.selected;
  // The selection of the page that is up starts where it is: nothing glides.
  state.main_sel = static_cast<float>(state.selected);
  state.options_sel = 0.0f;
  state.library_sel = 0.0f;
  state.keys_sel = 0.0f;
}

void reset_options(MenuState& state) {
  for (int i = 0; i < kSliderCount; ++i) {
    Slider& slider = state.sliders[static_cast<std::size_t>(i)];
    const SliderDefaults& defaults = kSliderDefaults[i];
    slider.kind = defaults.kind;
    slider.min = defaults.min;
    slider.max = defaults.max;
    slider.step = defaults.step;
    slider.value = defaults.value;
    slider.initial = defaults.value;
  }
  state.fullscreen = false;
  state.show_fps = true;
  state.notes = 0;
}

void set_language(MenuState& state, int language) {
  state.language = language == 1 ? 1 : 0;
  state.strings = state.language == 1 ? &text::kChinese : &text::kEnglish;
}

void apply_settings(MenuState& state) {
  if (state.config == nullptr) return;
  const MenuSettings& m = state.config->menu;
  set_language(state, m.language == "chinese" ? 1 : 0);
  reset_options(state);
  state.sliders[0].value = std::clamp(static_cast<float>(m.master_volume), 0.0f, 100.0f);
  state.sliders[1].value = std::clamp(static_cast<float>(m.music_volume), 0.0f, 100.0f);
  state.sliders[2].value = std::clamp(static_cast<float>(m.hit_sound_volume), 0.0f, 100.0f);
  state.sliders[3].value = std::clamp(m.scroll_speed, 0.5f, 3.0f);
  state.sliders[4].value = std::clamp(static_cast<float>(m.offset_ms), -100.0f, 100.0f);
  state.fullscreen = m.fullscreen;
  state.show_fps = m.show_fps;
  state.notes = m.notes == "hidden" ? 1 : 0;
  state.keymap = state.config->keymap;
}

void save(MenuState& state) {
  if (state.config == nullptr) return;
  std::string error;
  if (Config::save(*state.config, state.config_path, &error)) return;
  // The change itself stands; only its record is missing.
  std::fprintf(stderr, "menu: %s\n", error.c_str());
  show_message(state, state.strings->save_failed, error);
}

void store_settings(MenuState& state) {
  if (state.config == nullptr) return;
  MenuSettings& m = state.config->menu;
  const MenuSettings before = m;
  m.language = state.language == 1 ? "chinese" : "english";
  m.master_volume = static_cast<int>(state.sliders[0].value);
  m.music_volume = static_cast<int>(state.sliders[1].value);
  m.hit_sound_volume = static_cast<int>(state.sliders[2].value);
  m.scroll_speed = state.sliders[3].value;
  m.offset_ms = static_cast<int>(state.sliders[4].value);
  m.fullscreen = state.fullscreen;
  m.show_fps = state.show_fps;
  m.notes = state.notes == 1 ? "hidden" : "normal";
  if (same(before, m)) return;
  state.settings_changed = true;
  save(state);
}

const Disk* selected_disk(const MenuState& state) {
  if (state.disk_selected < 0 || state.disk_selected >= static_cast<int>(state.disks.size())) {
    return nullptr;
  }
  return &state.disks[static_cast<std::size_t>(state.disk_selected)];
}

void refresh_disks(MenuState& state) {
  const std::string path = selected_disk(state) != nullptr ? selected_disk(state)->path : std::string();
  state.disks = state.config != nullptr ? scan_library(state.config->menu.music_dir)
                                        : std::vector<Disk>();
  state.disk_selected = -1;
  for (std::size_t i = 0; i < state.disks.size(); ++i) {
    if (!path.empty() && state.disks[i].path == path) state.disk_selected = static_cast<int>(i);
  }
  const int pages = std::max(1, (static_cast<int>(state.disks.size()) + kLibraryRows - 1) / kLibraryRows);
  state.disk_page = std::clamp(state.disk_page, 0, pages - 1);
}

void show_message(MenuState& state, std::string line1, std::string line2) {
  state.message_open = true;
  state.message_line1 = std::move(line1);
  state.message_line2 = std::move(line2);
  state.input = ui::Input{};
}

bool key_down(MenuState& state, SDL_Keycode key, std::int64_t now_ns) {
  const bool press = is_press(key);
  if (state.message_open) {
    if (press || key == SDLK_ESCAPE) activate(state, message_box::Ok, now_ns);
    return true;  // a note takes every key
  }
  switch (state.page) {
    case Page::Main:
      if (key == SDLK_UP) {
        state.selected = (state.selected + main_page::Count - 1) % main_page::Count;
      } else if (key == SDLK_DOWN) {
        state.selected = (state.selected + 1) % main_page::Count;
      } else if (key >= SDLK_1 && key <= SDLK_4) {
        activate(state, key - SDLK_1, now_ns);
      } else if (press) {
        activate(state, state.selected, now_ns);
      } else if (key == SDLK_ESCAPE) {
        state.quit = true;
      } else {
        return false;
      }
      return true;

    case Page::Options: {
      const int focus = state.input.focus;
      if (key == SDLK_UP) {
        state.input.step(-1, options_page::Count);
      } else if (key == SDLK_DOWN || key == SDLK_TAB) {
        state.input.step(1, options_page::Count);
      } else if (key == SDLK_LEFT || key == SDLK_RIGHT) {
        const int direction = key == SDLK_LEFT ? -1 : 1;
        if (focus <= options_page::Slider4) {
          adjust_slider(state, focus, direction);
        } else if (focus == options_page::NotesNormal || focus == options_page::NotesHidden) {
          activate(state, direction < 0 ? options_page::NotesNormal : options_page::NotesHidden, now_ns);
        } else if (focus == options_page::English || focus == options_page::Chinese) {
          activate(state, direction < 0 ? options_page::English : options_page::Chinese, now_ns);
        }
      } else if (press) {
        activate(state, focus, now_ns);
      } else if (key == SDLK_ESCAPE) {
        enter(state, Page::Main);
      } else {
        return false;
      }
      return true;
    }

    case Page::Library:
      if (key == SDLK_UP) {
        state.input.step(-1, library_page::Count);
      } else if (key == SDLK_DOWN || key == SDLK_TAB) {
        state.input.step(1, library_page::Count);
      } else if (key == SDLK_LEFT) {
        activate(state, library_page::Prev, now_ns);
      } else if (key == SDLK_RIGHT) {
        activate(state, library_page::Next, now_ns);
      } else if (press) {
        activate(state, state.input.focus, now_ns);
      } else if (key == SDLK_ESCAPE) {
        enter(state, Page::Main);
      } else {
        return false;
      }
      return true;

    case Page::Keys:
      if (state.listening >= 0) {
        // Any key at all is the one the player wants; Escape backs out.
        if (key == SDLK_ESCAPE) state.listening = -1; else bind(state, state.listening, key);
      } else if (key == SDLK_LEFT) {
        state.input.step(-1, keys_page::Count);
      } else if (key == SDLK_RIGHT || key == SDLK_TAB) {
        state.input.step(1, keys_page::Count);
      } else if (press) {
        activate(state, state.input.focus, now_ns);
      } else if (key == SDLK_ESCAPE) {
        enter(state, Page::Options);
      } else {
        return false;
      }
      return true;

    case Page::Loading:
      if (press || key == SDLK_ESCAPE) activate(state, loading_page::Cancel, now_ns);
      return true;  // the page takes every key while it is up
  }
  return false;
}


void tick(MenuState& state, std::int64_t now_ns) {
  if (state.pending < 0 || state.fracture.active(now_ns)) return;
  const int control = state.pending;
  state.pending = -1;
  finish(state, control);
}

}  // namespace harker::app::menu
