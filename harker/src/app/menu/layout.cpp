#include "app/menu/layout.hpp"

#include <algorithm>

#include "app/menu/pages.hpp"

namespace harker::app::menu {
namespace {

// The menu is laid out on the grid of its text: a cell is 14 by 28 pixels,
// so every row here is a whole number of cells and the words sit in the
// rectangles they are hit with.
constexpr float kRow = 28.0f;
constexpr float kCell = 14.0f;
constexpr float kLeft = 42.0f;  // three cells in

// The options page: five sliders two rows apart, then two boxes, two rows
// of two choices, and the three buttons.
constexpr float kOptionsTop = 98.0f;
constexpr float kOptionsSliderPitch = 56.0f;
constexpr float kOptionsChecksTop = 392.0f;
constexpr float kOptionsRadiosTop = 476.0f;
constexpr float kOptionsButtonsTop = 588.0f;
// The library: one row per disk, the page bar, the buttons.
constexpr float kLibraryTop = 104.0f;
constexpr float kLibraryBarTop = 364.0f;
constexpr float kLibraryButtonsTop = 532.0f;

constexpr float kOptionButtonWidth = 308.0f;  // 22 cells
constexpr float kLibraryRowWidth = 644.0f;    // 46 cells
constexpr float kLibraryActionWidth = 168.0f;  // 12 cells: Play / Import / Erase / Delete
constexpr float kLibraryPageButtonWidth = 140.0f;  // 10 cells
constexpr float kLoadingButtonWidth = 252.0f;  // 18 cells
constexpr float kBackWidth = 168.0f;           // 12 cells
constexpr float kBackTop = 28.0f;
constexpr float kMessageWidth = 616.0f;        // 44 cells
constexpr float kMessageHeight = 252.0f;       // 9 rows
constexpr float kMessageButtonWidth = 224.0f;  // 16 cells
constexpr float kKeyCapTop = 252.0f;

}  // namespace

int library_pages(const MenuState& state) {
  const int count = static_cast<int>(state.disks.size());
  return std::max(1, (count + kLibraryRows - 1) / kLibraryRows);
}

SDL_FRect slider_track(const MenuState& state, int slider) {
  const float right = static_cast<float>(state.width) - kLeft;
  const float y = kOptionsTop + static_cast<float>(slider) * kOptionsSliderPitch;
  // 22 cells of bar, between two brackets, and the value at the far right.
  return SDL_FRect{right - 112.0f - 22.0f * kCell, y + 8.0f, 22.0f * kCell, kRow};
}

SDL_FRect message_rect(const MenuState& state) {
  return SDL_FRect{(static_cast<float>(state.width) - kMessageWidth) / 2.0f,
                   (static_cast<float>(state.height) - kMessageHeight) / 2.0f, kMessageWidth,
                   kMessageHeight};
}

Layout build_layout(const MenuState& state) {
  const float right = static_cast<float>(state.width) - kLeft;
  Layout layout;

  // A note takes every input: it has one control, and nothing else is hit.
  if (state.message_open) {
    const SDL_FRect block = message_rect(state);
    layout.rects.push_back(SDL_FRect{block.x + (block.w - kMessageButtonWidth) / 2.0f,
                                     block.y + block.h - 2.0f * kRow, kMessageButtonWidth, kRow});
    return layout;
  }

  const auto back = [&] {
    layout.rects.push_back(SDL_FRect{right - kBackWidth, kBackTop, kBackWidth, kRow});
  };
  const auto row = [&](float y, float w, float h) {
    layout.rects.push_back(SDL_FRect{kLeft, y, w, h});
  };

  switch (state.page) {
    case Page::Main:
      for (int i = 0; i < main_page::Count; ++i) {
        row(224.0f + static_cast<float>(i) * 2.0f * kRow, 26.0f * kCell, kRow);
      }
      break;

    case Page::Options: {
      for (int i = 0; i < kSliderCount; ++i) {
        row(kOptionsTop + static_cast<float>(i) * kOptionsSliderPitch, right - kLeft, 2.0f * kRow);
      }
      row(kOptionsChecksTop, right - kLeft, kRow);
      row(kOptionsChecksTop + kRow, right - kLeft, kRow);
      // Two rows of two choices: the name of the row and its first choice,
      // then the second choice.
      for (int pair = 0; pair < 2; ++pair) {
        const float y = kOptionsRadiosTop + static_cast<float>(pair) * kRow;
        row(y, 30.0f * kCell, kRow);
        layout.rects.push_back(SDL_FRect{kLeft + 30.0f * kCell, y, 30.0f * kCell, kRow});
      }
      // The three buttons, in a row.
      for (int i = 0; i < 3; ++i) {
        layout.rects.push_back(SDL_FRect{kLeft + static_cast<float>(i) * (kOptionButtonWidth + 2.0f * kCell),
                                         kOptionsButtonsTop, kOptionButtonWidth, kRow});
      }
      back();
      break;
    }

    case Page::Library: {
      for (int i = 0; i < kLibraryRows; ++i) row(kLibraryTop + static_cast<float>(i) * kRow, kLibraryRowWidth, kRow);
      // The keyboard walks the buttons in the order they are pushed: Play and
      // Import first (the two main actions), then the page turns, then what
      // can be done to a disk. On the screen Play/Import/Erase/Delete sit on
      // the left and Prev/Next on the right.
      constexpr float gap = 16.0f;
      layout.rects.push_back(SDL_FRect{kLeft, kLibraryButtonsTop, kLibraryActionWidth, kRow});
      layout.rects.push_back(
          SDL_FRect{kLeft + kLibraryActionWidth + gap, kLibraryButtonsTop, kLibraryActionWidth, kRow});
      layout.rects.push_back(SDL_FRect{right - 2.0f * kLibraryPageButtonWidth - gap,
                                       kLibraryButtonsTop, kLibraryPageButtonWidth, kRow});
      layout.rects.push_back(
          SDL_FRect{right - kLibraryPageButtonWidth, kLibraryButtonsTop, kLibraryPageButtonWidth, kRow});
      layout.rects.push_back(SDL_FRect{kLeft + 2.0f * (kLibraryActionWidth + gap), kLibraryButtonsTop,
                                       kLibraryActionWidth, kRow});
      layout.rects.push_back(SDL_FRect{kLeft + 3.0f * (kLibraryActionWidth + gap), kLibraryButtonsTop,
                                       kLibraryActionWidth, kRow});
      back();
      break;
    }

    case Page::Keys: {
      const float cap = 10.0f * kCell;
      const float caps = static_cast<float>(kGameLanes) * cap + static_cast<float>(kGameLanes - 1) * 4.0f * kCell;
      const float x0 = (static_cast<float>(state.width) - caps) / 2.0f;
      for (int i = 0; i < kGameLanes; ++i) {
        layout.rects.push_back(SDL_FRect{x0 + static_cast<float>(i) * (cap + 4.0f * kCell), kKeyCapTop, cap,
                                         5.0f * kRow});
      }
      back();
      break;
    }

    case Page::Loading:
      layout.rects.push_back(SDL_FRect{kLeft, 392.0f, kLoadingButtonWidth, kRow});
      break;
  }
  return layout;
}

}  // namespace harker::app::menu
