#pragma once

#include <SDL3/SDL.h>

#include <string>
#include <utility>
#include <vector>

#include "platform/input.hpp"
#include "platform/keymap.hpp"
#include "platform/playfield.hpp"

namespace harker::platform {

// The desktop window: SDL3 window, SDL_Renderer and the input queue. Windows,
// macOS and Linux share this file; only the audio backend differs there.
class SdlHost {
 public:
  struct Options {
    std::string title = "harker";
    int width = 1280;
    int height = 720;
    // How many virtual lanes the game has.
    int lanes = 4;
    // How wide one lane is, in logical pixels, and the space between the two
    // halves of the lanes. The picture draws the lanes with these numbers, so
    // a touch lands on the lane under the finger.
    float lane_width = Playfield::kLaneWidth;
    float lane_gap = Playfield::kLaneGap;
    // Which physical keys press which lane.
    Keymap keymap;
    bool resizable = true;
  };

  using InputHandler = void (*)(void* ctx, const InputEvent& event);
  using FocusHandler = void (*)(void* ctx);

  SdlHost() = default;
  ~SdlHost();
  SdlHost(const SdlHost&) = delete;
  SdlHost& operator=(const SdlHost&) = delete;

  bool init(const Options& options, std::string* error);
  void shutdown();

  // Switches between the windowed and the fullscreen presentation. The
  // logical size does not change, so the picture keeps its layout.
  bool set_fullscreen(bool fullscreen);
  bool fullscreen() const { return fullscreen_; }

  // Changes the key bindings while the program runs. The new bindings are
  // checked as a whole first: when a key name is unknown or a lane is out of
  // range nothing changes, false is returned and `error` says why.
  bool set_keymap(const Keymap& keymap, std::string* error);

  // Drains the event queue. `on_input` receives every key and pointer event
  // with the timestamp the system gave it. A press or release that lands on a
  // lane carries that lane; everything else (keys that are not bound, the
  // pointer moving) carries lane = -1, and pointer events carry their position
  // in logical pixels. Escape is reported like any other key: the caller
  // decides what it means. `on_focus_lost` and `on_focus_gained` fire when the
  // window loses or regains focus. Returns false once the window was closed.
  bool poll(void* ctx, InputHandler on_input, FocusHandler on_focus_lost,
            FocusHandler on_focus_gained = nullptr);

  SDL_Renderer* renderer() const { return renderer_; }
  SDL_Window* window() const { return window_; }
  int width() const { return width_; }
  int height() const { return height_; }

 private:
  bool resolve_bindings(const Keymap& keymap, std::string* error);

  SDL_Window* window_ = nullptr;
  SDL_Renderer* renderer_ = nullptr;
  int width_ = 0;
  int height_ = 0;
  int lanes_ = 4;
  bool running_ = false;
  bool fullscreen_ = false;
  // Where the lanes are drawn, so that a touch lands on the lane under the
  // finger and not on the one that happens to be at the same window position.
  Playfield playfield_;
  // The key bindings, resolved to the scancodes this platform knows.
  std::vector<std::pair<SDL_Scancode, int>> bindings_;
  // Which lane each finger and the mouse button went down on, so the release
  // goes to the same lane even if the pointer has moved. A finger that
  // slides across an edge moves to the lane on the other side of it.
  std::vector<std::pair<SDL_FingerID, int>> finger_lane_;
  std::vector<std::pair<SDL_MouseID, int>> mouse_lane_;
};

}  // namespace harker::platform
