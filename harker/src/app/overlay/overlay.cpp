#include "app/overlay/overlay.hpp"

#include <algorithm>
#include <cmath>

#include "app/ui/term.hpp"

namespace harker::app {
namespace {

// The same grid as the menu's: the monospace face at twice its size, 91
// columns and 25 rows.
constexpr int kCols = 91;
constexpr int kRows = 25;
constexpr float kScale = 2.0f;
constexpr float kCell = 14.0f;
constexpr float kRow = 28.0f;
constexpr int kBlockCols = 44;

// How strongly button `i` answers to the focus at `pos`, a number that
// glides from one button to the next: 1 for the focused one, fading to
// nothing a place and a half away.
float weight(int i, float pos) {
  return std::max(0.0f, 1.0f - std::fabs(static_cast<float>(i) - pos) / 1.6f);
}

// How much of the selection item `i` has: 1 for the selected one, 0 for
// the items around it, and in between while the selection glides over it.
float chosen(int i, float sel) {
  return std::clamp((weight(i, sel) - 0.5f) * 2.0f, 0.0f, 1.0f);
}

// How far button `i` is pushed out of the way of the focused one.
float push(int i, float pos) {
  return std::max(0.0f, 1.0f - std::fabs(static_cast<float>(i) - pos) / 2.2f);
}

}  // namespace

void Overlay::init(const Theme& theme, Resources& resources, int width, int height) {
  theme_ = &theme;
  font_ = &resources.mono();
  width_ = width;
  height_ = height;
  layout();
}

void Overlay::set_buttons(std::vector<std::string> labels) {
  buttons_ = std::move(labels);
  input_ = ui::Input{};
  focus_pos_ = 0.0f;
  layout();
}

void Overlay::layout() {
  // A border, a blank row, the title, a blank row, the lines, a blank row,
  // then the buttons with a blank row between them, and a border.
  const int lines = static_cast<int>(lines_.size());
  const int buttons = static_cast<int>(buttons_.size());
  block_rows_ = lines + 2 * buttons + 5;
  block_col_ = (kCols - kBlockCols) / 2;
  block_row_ = std::max(0, (kRows - block_rows_) / 2);
  rects_.clear();
  for (int i = 0; i < buttons; ++i) {
    rects_.push_back(SDL_FRect{static_cast<float>(block_col_ + 4) * kCell,
                               static_cast<float>(block_row_ + 5 + lines + 2 * i) * kRow,
                               static_cast<float>(kBlockCols - 8) * kCell, kRow});
  }
}

bool Overlay::handle_event(const platform::InputEvent& event) {
  using platform::InputEvent;
  const int count = static_cast<int>(rects_.size());
  if (event.source == InputEvent::Source::Keyboard) {
    if (!event.down || count == 0) return false;
    if (event.key == SDLK_UP) {
      input_.step(-1, count);
    } else if (event.key == SDLK_DOWN || event.key == SDLK_TAB) {
      input_.step(1, count);
    } else if (event.key == SDLK_RETURN || event.key == SDLK_KP_ENTER || event.key == SDLK_SPACE) {
      pressed_button_ = input_.focus;
    } else {
      return false;  // anything else is the program's, Esc included
    }
    return true;
  }
  if (event.motion) {
    input_.moved(rects_, event.x, event.y);
    return true;
  }
  if (event.down) {
    input_.down(rects_, event.x, event.y);
    return true;
  }
  // A press counts when it began and ended on the same button.
  const int button = input_.up(rects_, event.x, event.y);
  if (button >= 0) {
    input_.focus = button;
    pressed_button_ = button;
  }
  return true;
}

void Overlay::draw(Frame& frame) {
  const Theme::Color& c = frame.theme.color;
  const Theme::Color::Term& tc = c.term;
  Paint& paint = frame.paint;
  layout();

  // The focus glides after the button it is on.
  const float dt = last_draw_ns_ > 0
                       ? std::clamp(static_cast<float>(frame.now_ns - last_draw_ns_) / 1.0e9f, 0.0f,
                                    0.1f)
                       : 0.0f;
  last_draw_ns_ = frame.now_ns;
  focus_pos_ += (static_cast<float>(input_.focus) - focus_pos_) * (1.0f - std::exp(-dt / 0.055f));

  ui::Term term(kCols, kRows);
  term.set_cells(kCell, kRow);
  // What lies under the block is dimmed, and the block is a framed panel.
  SDL_Color veil = tc.background;
  veil.a = 220;
  term.block(0, 0, kCols, kRows + 1, veil);
  term.panel(block_col_, block_row_, kBlockCols, block_rows_, tc.surface, tc.amber, tc.amber);
  term.centre(block_col_, block_row_ + 2, kBlockCols, title_, tc.amber);
  for (std::size_t i = 0; i < lines_.size(); ++i) {
    term.centre(block_col_, block_row_ + 4 + static_cast<int>(i), kBlockCols, lines_[i],
                i == 0 ? tc.white : tc.text);
  }
  // The buttons, in a column. The one the keyboard is on is larger, on a
  // block of colour; the ones around it make room.
  for (std::size_t i = 0; i < rects_.size(); ++i) {
    const int index = static_cast<int>(i);
    const SDL_FRect& r = rects_[i];
    const float d = static_cast<float>(index) - focus_pos_;
    const float w = chosen(index, focus_pos_);
    const float size = 1.0f + 0.18f * w;
    const float h = kRow * size;
    const float wide = r.w + 56.0f * w;
    const float x = r.x - 28.0f * w;
    const float y = r.y + (d > 0.0f ? 1.0f : d < 0.0f ? -1.0f : 0.0f) * 9.0f * push(index, focus_pos_) -
                    (h - kRow) / 2.0f;
    const std::string text = "[ " + buttons_[i] + " ]";
    const float text_w = static_cast<float>(ui::cells_of(text)) * kCell * size;
    if (w > 0.5f) {
      term.block_px(x, y, wide, h, c.accent, c.accent_2);
      term.put_px(x + (wide - text_w) / 2.0f, y, text, tc.background, size);
    } else {
      term.block_px(x, y, wide, h, tc.surface_2, tc.surface_2);
      term.outline_px(x, y, wide, h, 2.0f, tc.border);
      term.put_px(x + (wide - text_w) / 2.0f, y, text, tc.text, size);
    }
  }
  term.draw(paint, *font_, 0.0f, 0.0f, kScale);
}

}  // namespace harker::app
