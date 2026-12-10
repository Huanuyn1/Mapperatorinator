#pragma once

#include <SDL3/SDL_keycode.h>

#include <cstdint>

namespace harker::platform {

// One key, touch or mouse event as the window system delivered it.
struct InputEvent {
  enum class Source : std::uint8_t { Keyboard, Touch, Mouse };

  // The lane this event presses or releases, or -1 when it is not a lane
  // event: a key that is not bound, a pointer that moved, a press outside
  // the lanes.
  int lane = -1;
  bool down = false;
  Source source = Source::Keyboard;
  std::int64_t event_ns = 0;  // when the system recorded the event
  std::int64_t recv_ns = 0;   // when this process read it from the queue

  // For the user interface. The game does not read these.
  bool motion = false;            // the pointer moved; `down` means nothing
  float x = 0.0f;                 // pointer position in logical pixels
  float y = 0.0f;
  SDL_Keycode key = SDLK_UNKNOWN;  // the key of a keyboard event
  // A press or release made by a finger that slid across the edge of a lane,
  // not by a finger that came down or went up. Only the playfield wants it.
  bool slide = false;
  int wheel = 0;                  // mouse wheel notches: positive is down
};

}  // namespace harker::platform
