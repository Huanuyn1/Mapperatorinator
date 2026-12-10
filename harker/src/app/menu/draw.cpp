#include "app/menu/draw.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

#include "app/menu/layout.hpp"
#include "app/menu/pages.hpp"
#include "app/ui/fracture.hpp"
#include "app/ui/term.hpp"

namespace harker::app::menu {
namespace {

using ui::Term;

// The menu's grid: the monospace face at twice its size, so a cell is 14 by
// 28 pixels: 91 columns and 25 rows, the size of a terminal. The last two
// rows are the prompt and the status line.
constexpr int kCols = 91;
constexpr int kRows = 25;
constexpr float kScale = 2.0f;
constexpr float kCell = 14.0f;
constexpr float kRow = 28.0f;
constexpr int kPromptRow = 22;
constexpr int kStatusRow = 24;
// How long the boot log is shown, how long a page change sweeps the screen.
constexpr std::int64_t kBootNs = 1'600'000'000;
constexpr std::int64_t kSweepNs = 160'000'000;

int col_of(float x) { return static_cast<int>(x / kCell + 0.5f); }
// The row that holds `y`.
int row_of(float y) { return static_cast<int>(y / kRow); }

std::string with(std::string_view head, std::string_view text) {
  return std::string(head).append(text);
}

// The same colour with its alpha set, `alpha` from 0 to 1.
SDL_Color with_alpha(SDL_Color color, float alpha) {
  color.a = static_cast<Uint8>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
  return color;
}

// A colour moved towards `other` by `amount`, 0 to 1.
SDL_Color towards(SDL_Color color, SDL_Color other, float amount) {
  const auto channel = [amount](Uint8 from, Uint8 to) {
    return static_cast<Uint8>(from + (static_cast<float>(to) - from) * amount);
  };
  return SDL_Color{channel(color.r, other.r), channel(color.g, other.g), channel(color.b, other.b),
                   color.a};
}

// How strongly item `i` of a list answers to the selection at `sel`, a
// number that glides from one item to the next: 1 for the selected one,
// fading to nothing a place and a half away.
float weight(int i, float sel) {
  return std::max(0.0f, 1.0f - std::fabs(static_cast<float>(i) - sel) / 1.6f);
}

// How much of the selection item `i` has: 1 for the selected one, 0 for
// the items around it, and in between while the selection glides over it.
float chosen(int i, float sel) {
  return std::clamp((weight(i, sel) - 0.5f) * 2.0f, 0.0f, 1.0f);
}

// How far item `i` is pushed out of the way of the selection: the nearer,
// the more.
float push(int i, float sel) {
  return std::max(0.0f, 1.0f - std::fabs(static_cast<float>(i) - sel) / 2.2f);
}

// Which way item `i` is pushed: down below the selection, up above it.
float side(int i, float sel) {
  const float d = static_cast<float>(i) - sel;
  return d > 0.0f ? 1.0f : d < 0.0f ? -1.0f : 0.0f;
}

// The path and the command of a page: what the status line and the prompt
// show.
const char* path_of(Page page) {
  switch (page) {
    case Page::Main: return "menu";
    case Page::Options: return "options";
    case Page::Library: return "library";
    case Page::Keys: return "keys";
    case Page::Loading: return "loading";
  }
  return "menu";
}

const char* command_of(Page page) {
  switch (page) {
    case Page::Main: return "./menu";
    case Page::Options: return "./options --set";
    case Page::Library: return "./ls music/";
    case Page::Keys: return "./keymap";
    case Page::Loading: return "./load";
  }
  return "./menu";
}

// A button: its label in brackets, centred in its rectangle. The one the
// keyboard is on or the pointer is over is a block of colour; the others
// are a framed block.
void draw_button(Term& t, const Theme::Color::Term& tc, const Theme::Color& c, const SDL_FRect& r,
                 std::string_view label, bool hot, bool primary) {
  const int col = col_of(r.x);
  const int row = row_of(r.y + r.h / 2.0f);
  const int cells = static_cast<int>(r.w / kCell);
  const std::string text = with("[ ", label) + " ]";
  if (hot) {
    t.gradient(col, row, cells, c.accent, c.accent_2);
    t.centre(col, row, cells, text, tc.background);
  } else {
    t.block(col, row, cells, 1, tc.surface_2);
    t.outline(col, row, cells, 1, 2.0f, primary ? tc.amber : tc.border);
    t.centre(col, row, cells, text, primary ? tc.amber : tc.text);
  }
}

// The title of a page, a rule under it, and the way back.
void draw_header(Term& t, const MenuState& s, const Layout& layout, const Theme::Color::Term& tc,
                 const Theme::Color& c, std::string_view title) {
  t.put(3, 1, title, tc.white);
  t.rule(3, 2, kCols - 6, 2.0f, tc.border);
  const int back = static_cast<int>(layout.rects.size()) - 1;
  const bool hot = s.input.hover == back || s.input.pressed == back;
  const std::string text = with("[ESC] ", s.strings->back);
  const int col = kCols - 3 - ui::cells_of(text);
  if (hot) {
    t.gradient(col, 1, ui::cells_of(text), c.accent, c.accent_2);
    t.put(col, 1, text, tc.background);
  } else {
    t.put(col, 1, text, tc.cyan);
  }
}

// The wordmark: HARKER in blocks, amber at the left and mint at the right.
constexpr const char* kLogo[5] = {
    "██   ██  ███   ██████  ██   ██ ███████ ███████",
    "██   ██ ██ ██  ██   ██ ██  ██  ██      ██     ",
    "███████ ███████ ██████  █████   █████   █████  ",
    "██   ██ ██   ██ ██   ██ ██  ██  ██      ██     ",
    "██   ██ ██   ██ ██   ██ ██   ██ ███████ ███████",
};

void draw_logo(Term& t, const Theme::Color& c, int col, int row) {
  for (int r = 0; r < 5; ++r) {
    const std::string_view line = kLogo[r];
    int cell = 0;
    for (std::size_t i = 0; i < line.size(); ++cell) {
      if (line[i] == ' ') {
        ++i;
        continue;
      }
      // A block character is three bytes; the colour follows the column.
      t.block(col + cell, row + r, 1, 1,
              towards(c.accent, c.accent_2, static_cast<float>(cell) / 51.0f));
      i += 3;
    }
  }
}

void draw_main(Term& t, const MenuState& s, const Layout& layout, const Theme::Color::Term& tc,
               const Theme::Color& c) {
  draw_logo(t, c, 3, 1);
  t.put(3, 6, "// four-key rhythm terminal", tc.dim);
  t.put(kCols - 3 - ui::cells_of(s.strings->version), 6, s.strings->version, tc.muted);
  t.rule(3, 7, 44, 2.0f, tc.border);
  // The selected item is half again as large, on a block that goes from
  // amber to mint; the items around it make room. The selection glides
  // from one to the next, and the block goes with it.
  for (int i = 0; i < main_page::Count; ++i) {
    // The item that is breaking is not drawn: its block is in pieces, and
    // its letters went with it.
    if (s.pending == i) continue;
    const float w = chosen(i, s.main_sel);
    const float y = layout.rects[static_cast<std::size_t>(i)].y + side(i, s.main_sel) * 16.0f * push(i, s.main_sel);
    const float size = 1.0f + 0.5f * w;  // the selected one is three times the face
    const float h = kRow * size;
    const float x = 42.0f + 14.0f * w;
    if (w > 0.0f) {
      const float alpha = std::min(1.0f, w * 1.5f);
      t.block_px(x, y - (h - kRow) / 2.0f, 364.0f + 42.0f * w, h, with_alpha(c.accent, alpha),
                 with_alpha(c.accent_2, alpha));
    }
    const float text_y = y - (h - kRow) / 2.0f;
    if (w > 0.5f) {
      t.put_px(x + 14.0f, text_y, with("> [" + std::to_string(i + 1) + "] ", label(s, i)),
               tc.background, size);
    } else {
      t.put_px(x + 14.0f, text_y, with("  [", std::to_string(i + 1) + "]"), tc.muted, size);
      t.put_px(x + 14.0f + 7.0f * kCell * size, text_y, label(s, i),
               s.input.hover == i ? tc.bright : tc.text, size);
    }
  }
  // What is in the drive: the disk that PLAY will load.
  const Disk* disk = selected_disk(s);
  t.panel(55, 8, 32, 5, tc.surface, tc.border, tc.amber);
  t.put(57, 9, "in the drive", tc.amber);
  t.put(57, 10, disk != nullptr ? disk->name : "empty", disk != nullptr ? tc.text : tc.muted);
  std::string keys = "keys  ";
  for (int lane = 0; lane < kGameLanes; ++lane) keys += platform::keymap_label(s.keymap, lane) + " ";
  t.put(57, 11, with("chart  ", disk != nullptr && disk->has_chart ? "yes" : "no") + "    " + keys,
        tc.dim);
  t.put(3, 18, "up/down select   enter run   1-4 jump   esc quit", tc.muted);
}

void draw_options(Term& t, const MenuState& s, const Layout& layout, const Theme::Color::Term& tc,
                  const Theme::Color& c) {
  draw_header(t, s, layout, tc, c, s.strings->options_title);
  for (int i = 0; i < options_page::Back; ++i) {
    const SDL_FRect& r = layout.rects[static_cast<std::size_t>(i)];
    const bool focused = s.input.focus == i;
    const bool hot = s.input.hover == i || s.input.pressed == i;
    if (i >= options_page::KeyBindings) {
      draw_button(t, tc, c, r, label(s, i), focused || hot, i == options_page::KeyBindings);
      continue;
    }
    // The row the keyboard is on has a backing of colour, its label is a
    // quarter larger, and the rows around it make room.
    const float w = chosen(i, s.options_sel);
    const float y = r.y + r.h / 2.0f - kRow / 2.0f + side(i, s.options_sel) * 9.0f * push(i, s.options_sel);
    const float size = 1.0f + 0.25f * w;
    const float text_y = y - (kRow * size - kRow) / 2.0f;
    if (w > 0.0f) {
      t.block_px(42.0f, y - 4.0f * w, 1196.0f, kRow + 8.0f * w, with_alpha(c.accent, 0.22f * w),
                 with_alpha(c.accent_2, 0.10f * w));
    }
    const SDL_Color color = focused || hot ? tc.bright : tc.text;
    const std::string_view text = label(s, i);
    t.put_px(42.0f, text_y, focused ? ">" : " ", tc.amber, size);
    if (i <= options_page::Slider4) {
      const Slider& slider = s.sliders[static_cast<std::size_t>(i)];
      const float fraction = (slider.value - slider.min) / (slider.max - slider.min);
      t.put_px(70.0f, text_y, text, color, size);
      // A track 6px thick, filled to the value, with a thumb one cell wide.
      const float track_x = 56.0f * kCell;
      const float track_w = 22.0f * kCell;
      t.block_px(track_x, y + 11.0f, track_w, 6.0f, with_alpha(tc.text, 0.14f),
                 with_alpha(tc.text, 0.14f));
      t.block_px(track_x, y + 11.0f, track_w * fraction, 6.0f, c.accent, c.accent_2);
      const float thumb =
          std::clamp(track_x + track_w * fraction - 7.0f, track_x, track_x + track_w - 14.0f);
      t.block_px(thumb, y, 14.0f, kRow, hot ? tc.white : tc.text, hot ? tc.white : tc.text);
      t.put_px(80.0f * kCell, text_y, value_text(s, i), tc.cyan, size);
    } else if (i == options_page::Fullscreen || i == options_page::ShowFps) {
      const bool on = i == options_page::Fullscreen ? s.fullscreen : s.show_fps;
      const int row = row_of(r.y + r.h / 2.0f);
      t.box(5, row, 18.0f, 18.0f, on ? c.accent : with_alpha(tc.background, 0.0f), 2.0f,
            on ? c.accent : tc.dim);
      t.put_px(98.0f, text_y, text, color, size);
    } else {
      // Two rows of two choices: the name of the row, then its two boxes.
      const bool notes = i == options_page::NotesNormal || i == options_page::NotesHidden;
      const int first = notes ? options_page::NotesNormal : options_page::English;
      const bool on = (notes ? s.notes : s.language) == i - first;
      const int col = 16 + (i - first) * 22;
      const int row = row_of(r.y + r.h / 2.0f);
      if (i == first) t.put(5, row, notes ? s.strings->notes : s.strings->language, tc.dim);
      t.box(col, row, 18.0f, 18.0f, on ? c.accent : with_alpha(tc.background, 0.0f), 2.0f,
            on ? c.accent : tc.dim);
      t.put_px(static_cast<float>(col + 2) * kCell, text_y, text, on ? tc.text : tc.dim, size);
    }
  }
}

void draw_library(Term& t, const MenuState& s, const Layout& layout, const Theme::Color::Term& tc,
                  const Theme::Color& c, std::int64_t now_ns) {
  draw_header(t, s, layout, tc, c, s.strings->library_title);
  const auto rect_of = [&](int control) { return layout.rects[static_cast<std::size_t>(control)]; };
  const auto hot = [&](int control) {
    return s.input.focus == control || s.input.hover == control || s.input.pressed == control;
  };
  if (s.disks.empty()) t.put(3, 4, s.strings->disk_none, tc.muted);
  for (int i = 0; i < kLibraryRows; ++i) {
    const int index = s.disk_page * kLibraryRows + i;
    if (index >= static_cast<int>(s.disks.size())) continue;
    const Disk& disk = s.disks[static_cast<std::size_t>(index)];
    const float w = chosen(i, s.library_sel);
    const float y = rect_of(i).y + side(i, s.library_sel) * 9.0f * push(i, s.library_sel);
    const float size = 1.0f + 0.25f * w;
    const float text_y = y - (kRow * size - kRow) / 2.0f;
    if (w > 0.0f) {
      t.block_px(42.0f, y - 4.0f * w, 644.0f, kRow + 8.0f * w, with_alpha(c.accent, 0.22f * w),
                 with_alpha(c.accent_2, 0.10f * w));
    }
    // The chosen disk is marked; the row the keyboard is on is lit.
    const bool chosen = s.disk_selected == index;
    t.put_px(42.0f, text_y, with(chosen ? "> " : "  ", disk.name),
             chosen ? tc.amber : hot(i) ? tc.bright : tc.text, size);
    // A package with a chart in it is marked with a star.
    if (disk.has_chart) t.put_px(43.0f * kCell, text_y, "*", chosen ? tc.amber : tc.dim, size);
  }
  // How far through the pages: a bar 8px thick.
  const int pages = library_pages(s);
  t.track(3, 13, 40, static_cast<float>(s.disk_page + 1) / static_cast<float>(pages), 8.0f, c.accent,
          c.accent_2, with_alpha(tc.text, 0.14f));
  char count[32];
  std::snprintf(count, sizeof(count), "%d / %d", s.disk_page + 1, pages);
  t.put(45, 13, count, tc.cyan);

  // What is known about the chosen disk.
  const Disk* chosen = selected_disk(s);
  t.panel(56, 4, 31, 6, tc.surface, tc.border, tc.amber);
  if (chosen != nullptr) {
    t.put(58, 5, chosen->name, tc.amber);
    t.put(58, 6, with("package   ", chosen->has_chart ? ".osz" : ".wav"), tc.dim);
    t.put(58, 7, with("chart     ", chosen->has_chart ? "yes" : "no"), tc.dim);
    std::string keys = "keys      ";
    for (int lane = 0; lane < kGameLanes; ++lane) keys += platform::keymap_label(s.keymap, lane) + " ";
    t.put(58, 8, keys, tc.cyan);
  } else {
    t.put(58, 5, "nothing chosen", tc.muted);
  }

  const bool armed = now_ns < s.delete_armed_until;
  draw_button(t, tc, c, rect_of(library_page::Play), label(s, library_page::Play),
              hot(library_page::Play), true);
  draw_button(t, tc, c, rect_of(library_page::Import), label(s, library_page::Import),
              hot(library_page::Import), false);
  draw_button(t, tc, c, rect_of(library_page::Prev), label(s, library_page::Prev),
              hot(library_page::Prev), false);
  draw_button(t, tc, c, rect_of(library_page::Next), label(s, library_page::Next),
              hot(library_page::Next), false);
  draw_button(t, tc, c, rect_of(library_page::Erase), label(s, library_page::Erase),
              hot(library_page::Erase), false);
  draw_button(t, tc, c, rect_of(library_page::Delete),
              armed ? std::string_view(s.strings->disk_confirm) : label(s, library_page::Delete),
              hot(library_page::Delete), armed);
  if (!s.status.empty()) t.put(3, 21, s.status, tc.red);
}

void draw_keys(Term& t, const MenuState& s, const Layout& layout, const Theme::Color::Term& tc,
               const Theme::Color& c) {
  draw_header(t, s, layout, tc, c, s.strings->keys_title);
  // The cap the keyboard is on grows, and the caps beside it make room.
  for (int i = 0; i < kGameLanes; ++i) {
    const SDL_FRect& r = layout.rects[static_cast<std::size_t>(i)];
    const float w = chosen(i, s.keys_sel);
    const float grow = 1.0f + 0.14f * w;
    const float cap_w = r.w * grow;
    const float cap_h = r.h * grow;
    const float x = r.x + side(i, s.keys_sel) * 24.0f * push(i, s.keys_sel) - (cap_w - r.w) / 2.0f;
    const float y = r.y - (cap_h - r.h) / 2.0f;
    const bool waiting = s.listening == i;
    // A key cap is a framed block in the colour of its lane; the one that
    // waits for a key is white.
    const SDL_Color color = waiting ? tc.white : c.lane[static_cast<std::size_t>(i)];
    t.block_px(x, y, cap_w, cap_h, tc.surface, tc.surface);
    t.outline_px(x, y, cap_w, cap_h, 3.0f, color);
    const std::string key = key_for_lane(s, i);
    const float size = 1.0f + 0.3f * w;
    const float text_w = static_cast<float>(ui::cells_of(key)) * kCell * size;
    t.put_px(x + (cap_w - text_w) / 2.0f, y + (cap_h - kRow * size) / 2.0f, key, color, size);
    if (w > 0.0f) {
      t.block_px(x + cap_w / 2.0f - 21.0f, y + cap_h + 8.0f, 42.0f, 4.0f, with_alpha(c.accent, w),
                 with_alpha(c.accent_2, w));
    }
  }
  const bool waiting = s.listening >= 0;
  t.put(3, 17, waiting ? s.strings->keys_waiting : s.strings->keys_hint,
        waiting ? tc.amber : tc.dim);
  t.put(3, 19, "touch screens have no keys to press: bind them in harker.conf", tc.muted);
  if (!s.status.empty()) t.put(3, 21, s.status, tc.red);
}

void draw_loading(Term& t, const MenuState& s, const Layout& layout, const Theme::Color::Term& tc,
                  const Theme::Color& c, std::int64_t now_ns) {
  t.put(3, 1, s.generating ? s.strings->download_generating : s.strings->download_loading,
        tc.white);
  t.rule(3, 2, kCols - 6, 2.0f, tc.border);
  t.put(5, 6, s.name, tc.text);
  // No bar when it has stopped: only why, and the way back.
  if (!s.error) {
    float fraction = static_cast<float>(s.fraction);
    if (fraction < 0.0f) {
      // Nothing to tell: the bar fills and empties, and fills again.
      const float phase = std::fmod(static_cast<float>(static_cast<double>(now_ns) / 1.4e9), 1.0f);
      fraction = phase < 0.5f ? phase * 2.0f : 2.0f - phase * 2.0f;
    }
    t.track(5, 8, 76, fraction, 10.0f, c.accent, c.accent_2, with_alpha(tc.text, 0.14f));
    if (s.fraction >= 0.0) {
      char percent[16];
      std::snprintf(percent, sizeof(percent), "%d %%", static_cast<int>(s.fraction * 100.0 + 0.5));
      t.put(83, 8, percent, tc.cyan);
    }
  }
  t.put(5, 10, s.stage, s.error ? tc.red : tc.cyan);
  if (s.generating && !s.error) {
    t.put(5, 12, "a loose .wav gets a chart made for it, and is replaced by a .osz", tc.muted);
  }
  draw_button(t, tc, c, layout.rects[0], label(s, loading_page::Cancel),
              s.input.hover == loading_page::Cancel || s.input.pressed == loading_page::Cancel,
              s.error);
}

// The note over a page: it covers the page, and is a framed panel in the
// middle of the screen.
void draw_message(Term& t, const MenuState& s, const Layout& layout, const Theme::Color::Term& tc,
                  const Theme::Color& c) {
  const SDL_FRect block = message_rect(s);
  const int col = col_of(block.x);
  const int row = row_of(block.y);
  t.block(0, 0, kCols, kRows, tc.background);
  t.panel(col, row, 44, 9, tc.surface, tc.amber, tc.amber);
  t.centre(col, row + 2, 44, s.message_line1, tc.white);
  t.centre(col, row + 4, 44, s.message_line2, tc.text);
  draw_button(t, tc, c, layout.rects[0], s.strings->button_ok,
              s.input.hover == message_box::Ok || s.input.pressed == message_box::Ok, true);
}

// The prompt: who is at the terminal, the command of the page, and a
// cursor that is there every other half second.
void draw_prompt(Term& t, const MenuState& s, const Theme::Color::Term& tc, std::int64_t now_ns) {
  const std::string command = command_of(s.page);
  t.put(3, kPromptRow, "guest@harker:~$", tc.amber);
  t.put(19, kPromptRow, command, tc.text);
  if ((now_ns / 500'000'000) % 2 == 0) {
    t.block(20 + ui::cells_of(command), kPromptRow, 1, 1, tc.amber);
  }
}

// The status line along the bottom: the brand, where the menu is, what is
// running, and the clock.
void draw_status(Term& t, const MenuState& s, const Theme::Color::Term& tc, const Theme::Color& c) {
  t.rule(1, kStatusRow - 1, kCols - 2, 2.0f, tc.border);
  t.block(1, kStatusRow, kCols - 2, 1, tc.surface_2);
  t.gradient(1, kStatusRow, 9, c.accent, c.accent_2);
  t.put(2, kStatusRow, "harker", tc.background);
  t.put(12, kStatusRow, with("~/", path_of(s.page)), tc.cyan);
  t.put(30, kStatusRow, "fx:grid", tc.muted);
  const std::time_t now = std::time(nullptr);
  const std::tm* local = std::localtime(&now);
  char clock[8] = "--:--";
  if (local != nullptr) {
    std::snprintf(clock, sizeof(clock), "%02d:%02d", local->tm_hour, local->tm_min);
  }
  t.put(kCols - 7, kStatusRow, clock, tc.amber);
}

// The boot log: a few lines that say what was found, typed out one after
// the other.
void draw_boot(Term& t, const MenuState& s, const Theme::Color::Term& tc, std::int64_t elapsed_ns) {
  const std::string lines[] = {
      "harker 0.1.0 // four-key rhythm terminal",
      "[ ok ] audio ........ null",
      "[ ok ] keys ......... D F J K",
      "[ ok ] library ...... " + std::to_string(s.disks.size()) + " disks",
      "[ ok ] display ...... " + std::to_string(s.width) + "x" + std::to_string(s.height),
  };
  int last = 0;
  int last_cells = 0;
  for (int i = 0; i < 5; ++i) {
    // One line every quarter of a second, eight milliseconds a cell.
    const std::int64_t since = elapsed_ns - static_cast<std::int64_t>(i) * 250'000'000;
    if (since < 0) break;
    const int total = ui::cells_of(lines[i]);
    const int shown = static_cast<int>(std::min<std::int64_t>(since / 8'000'000, total));
    t.put(3, 2 + i * 2, ui::clip(lines[i], shown), i == 0 ? tc.white : tc.cyan);
    last = 2 + i * 2;
    last_cells = shown;
  }
  if ((elapsed_ns / 250'000'000) % 2 == 0) t.block(4 + last_cells, last, 1, 1, tc.amber);
}

}  // namespace

void draw_menu(Frame& frame, const MenuState& state) {
  const Theme::Color& c = frame.theme.color;
  const Theme::Color::Term& tc = c.term;
  Paint& paint = frame.paint;
  const float width = static_cast<float>(state.width);
  const float height = static_cast<float>(state.height);
  paint.clear(tc.background);
  if (SDL_Texture* bg = state.backdrop_.texture(paint, frame.resources.mono(), tc, kCols, kRows,
                                                kScale, static_cast<int>(width),
                                                static_cast<int>(height))) {
    paint.texture(bg, SDL_FRect{0.0f, 0.0f, width, height});
  }

  // The selection of each page glides after the item that is selected: most
  // of the way in the first tenth of a second.
  const float dt = state.last_draw_ns > 0
                       ? std::clamp(static_cast<float>(frame.now_ns - state.last_draw_ns) / 1.0e9f,
                                    0.0f, 0.1f)
                       : 0.0f;
  state.last_draw_ns = frame.now_ns;
  const float glide = 1.0f - std::exp(-dt / 0.055f);
  const float focus = static_cast<float>(state.input.focus);
  state.main_sel += (static_cast<float>(state.selected) - state.main_sel) * glide;
  state.options_sel += (focus - state.options_sel) * glide;
  state.library_sel += (focus - state.library_sel) * glide;
  state.keys_sel += (focus - state.keys_sel) * glide;

  Term term(kCols, kRows);
  term.set_cells(kCell, kRow);
  const std::int64_t elapsed = frame.now_ns - state.boot_start_ns;
  if (elapsed >= 0 && elapsed < kBootNs) {
    draw_boot(term, state, tc, elapsed);
    term.draw(paint, frame.resources.mono(), 0.0f, 0.0f, kScale);
    return;
  }

  if (state.shown != state.page) {
    state.shown = state.page;
    state.sweep_at_ns = frame.now_ns;
  }
  const Layout layout = build_layout(state);
  if (state.message_open) {
    draw_message(term, state, layout, tc, c);
  } else {
    switch (state.page) {
      case Page::Main: draw_main(term, state, layout, tc, c); break;
      case Page::Options: draw_options(term, state, layout, tc, c); break;
      case Page::Library: draw_library(term, state, layout, tc, c, frame.now_ns); break;
      case Page::Keys: draw_keys(term, state, layout, tc, c); break;
      case Page::Loading: draw_loading(term, state, layout, tc, c, frame.now_ns); break;
    }
  }
  draw_prompt(term, state, tc, frame.now_ns);
  draw_status(term, state, tc, c);
  term.draw(paint, frame.resources.mono(), 0.0f, 0.0f, kScale);

  // The block that is breaking, over everything else: two colours, and the
  // cuts across the picture.
  std::vector<SDL_Vertex> shards;
  if (state.fracture.append(shards, c.accent, c.accent_2, tc.white, frame.now_ns)) {
    paint.geometry(shards.data(), static_cast<int>(shards.size()));
  }

  // A page change sweeps the screen: a line of light going down it.
  const std::int64_t sweep = frame.now_ns - state.sweep_at_ns;
  if (state.sweep_at_ns >= 0 && sweep >= 0 && sweep < kSweepNs) {
    const float y = height * static_cast<float>(sweep) / static_cast<float>(kSweepNs);
    std::vector<SDL_Vertex> shapes;
    Paint::append_fade(shapes, SDL_FRect{0.0f, y - 48.0f, width, 48.0f}, with_alpha(c.accent, 0.0f),
                       with_alpha(c.accent, 0.2f));
    Paint::append_line(shapes, geometry::Vec2{0.0f, y}, geometry::Vec2{width, y}, 2.0f, c.accent_2);
    paint.geometry(shapes.data(), static_cast<int>(shapes.size()));
  }
}

}  // namespace harker::app::menu
