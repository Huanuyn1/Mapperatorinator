#include "platform/desktop/sdl_host.hpp"

#include <algorithm>
#include <cstdio>

#include "platform/desktop/keymap_sdl.hpp"
#include "platform/host_time.hpp"

namespace harker::platform {
namespace {

// How far past the edge of its lane a finger has to slide before it counts
// as having moved to the next one, in logical pixels.
constexpr float kSlideMargin = 10.0f;

// The lane a scancode presses, or -1 when the key is not bound.
int bound_lane(const std::vector<std::pair<SDL_Scancode, int>>& bindings, SDL_Scancode scancode) {
  for (const auto& binding : bindings) {
    if (binding.first == scancode) return binding.second;
  }
  return -1;
}

}  // namespace

SdlHost::~SdlHost() { shutdown(); }

bool SdlHost::init(const Options& options, std::string* error) {
  // Touch and mouse must stay separate: a touch that also arrives as a mouse
  // click would be judged twice.
  SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
  SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");

  if (!SDL_Init(SDL_INIT_VIDEO)) {
    if (error != nullptr) *error = std::string("SDL_Init: ") + SDL_GetError();
    return false;
  }

  SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
  if (options.resizable) flags |= SDL_WINDOW_RESIZABLE;
  window_ = SDL_CreateWindow(options.title.c_str(), options.width, options.height, flags);
  if (window_ == nullptr) {
    if (error != nullptr) *error = std::string("SDL_CreateWindow: ") + SDL_GetError();
    shutdown();
    return false;
  }

  // Prefer the fast backends; opengles2 is SDL's fallback and is the slowest.
  // The driver's vsync is unreliable, so the frame rate is limited elsewhere.
  renderer_ = SDL_CreateRenderer(window_, "vulkan");
  if (renderer_ == nullptr) renderer_ = SDL_CreateRenderer(window_, "opengl");
  if (renderer_ == nullptr) renderer_ = SDL_CreateRenderer(window_, nullptr);
  if (renderer_ == nullptr) {
    if (error != nullptr) *error = std::string("SDL_CreateRenderer: ") + SDL_GetError();
    shutdown();
    return false;
  }
  // Vertical sync keeps the frame pacing even. Without it the frame time
  // jitters with how much each frame draws, and the picture reads as choppy
  // and torn. The input path was measured at ~0.03 ms of queueing, so vsync's
  // one frame is not where the lag was; it was the jitter.
  SDL_SetRenderVSync(renderer_, 1);
  // Which backend SDL picked tells whether the picture is on the GPU or is
  // being software-rendered; the latter is the usual reason a game feels
  // choppy no matter how little it draws.
  std::fprintf(stderr, "renderer: %s\n", SDL_GetRendererName(renderer_));

  // Drawing uses a fixed logical size; the window scales it and keeps the
  // aspect ratio, so a resized window never changes the layout.
  if (!SDL_SetRenderLogicalPresentation(renderer_, options.width, options.height,
                                        SDL_LOGICAL_PRESENTATION_LETTERBOX)) {
    if (error != nullptr) {
      *error = std::string("SDL_SetRenderLogicalPresentation: ") + SDL_GetError();
    }
    shutdown();
    return false;
  }

  width_ = options.width;
  height_ = options.height;
  lanes_ = std::max(options.lanes, 1);
  playfield_.width = width_;
  playfield_.lanes = lanes_;
  playfield_.lane_width = options.lane_width > 0.0f ? options.lane_width : Playfield::kLaneWidth;
  playfield_.lane_gap = options.lane_gap >= 0.0f ? options.lane_gap : Playfield::kLaneGap;

  // Resolve the key names of the keymap to the scancodes of this platform.
  if (!resolve_bindings(options.keymap, error)) {
    shutdown();
    return false;
  }

  running_ = true;
  return true;
}

bool SdlHost::resolve_bindings(const Keymap& keymap, std::string* error) {
  std::vector<std::pair<SDL_Scancode, int>> resolved;
  resolved.reserve(keymap.bindings.size());
  for (const Keymap::Binding& binding : keymap.bindings) {
    if (binding.lane < 0 || binding.lane >= lanes_) {
      if (error != nullptr) {
        *error = "key '" + binding.key + "' is bound to lane " + std::to_string(binding.lane) +
                 ", but the game has " + std::to_string(lanes_) + " lanes";
      }
      return false;
    }
    const SDL_Scancode scancode = scancode_for_key_name(binding.key);
    if (scancode == SDL_SCANCODE_UNKNOWN) {
      if (error != nullptr) {
        *error = "unknown key name: " + binding.key;
        const std::string suggestions = key_name_suggestions(binding.key);
        if (!suggestions.empty()) *error += " (did you mean " + suggestions + "?)";
      }
      return false;
    }
    resolved.emplace_back(scancode, binding.lane);
  }
  // Only now, with every binding known to be good, do the old ones go.
  bindings_ = std::move(resolved);
  return true;
}

bool SdlHost::set_keymap(const Keymap& keymap, std::string* error) {
  return resolve_bindings(keymap, error);
}

void SdlHost::shutdown() {
  if (renderer_ != nullptr) SDL_DestroyRenderer(renderer_);
  if (window_ != nullptr) SDL_DestroyWindow(window_);
  renderer_ = nullptr;
  window_ = nullptr;
  if (running_) SDL_Quit();
  running_ = false;
}

bool SdlHost::set_fullscreen(bool fullscreen) {
  if (window_ == nullptr) return false;
  if (!SDL_SetWindowFullscreen(window_, fullscreen)) return false;
  fullscreen_ = fullscreen;
  return true;
}


bool SdlHost::poll(void* ctx, InputHandler on_input, FocusHandler on_focus_lost,
                   FocusHandler on_focus_gained) {
  SDL_Event e;
  while (SDL_PollEvent(&e)) {
    const std::int64_t recv_ns = host_now_ns();
    switch (e.type) {
      case SDL_EVENT_QUIT:
        running_ = false;
        break;

      case SDL_EVENT_KEY_DOWN:
      case SDL_EVENT_KEY_UP: {
        if (e.key.repeat || on_input == nullptr) break;
        // Every key is reported, bound or not, so that a menu can use the
        // arrows, Return and Escape. Escape no longer quits here.
        InputEvent event;
        event.lane = bound_lane(bindings_, e.key.scancode);
        if (event.lane >= lanes_) event.lane = -1;
        event.down = e.key.down;
        event.source = InputEvent::Source::Keyboard;
        event.event_ns = static_cast<std::int64_t>(e.key.timestamp);
        event.recv_ns = recv_ns;
        event.key = e.key.key;
        on_input(ctx, event);
        break;
      }

      case SDL_EVENT_FINGER_DOWN:
      case SDL_EVENT_FINGER_UP:
      case SDL_EVENT_FINGER_CANCELED: {
        if (on_input == nullptr) break;
        // Where the finger is on the picture, in logical pixels: the
        // interface uses it, and so does the lane.
        SDL_ConvertEventToRenderCoordinates(renderer_, &e);
        const bool down = e.type == SDL_EVENT_FINGER_DOWN;
        int lane = -1;
        if (down) {
          lane = playfield_.lane_at(e.tfinger.x);
          finger_lane_.emplace_back(e.tfinger.fingerID, lane);
        } else {
          for (std::size_t i = 0; i < finger_lane_.size(); ++i) {
            if (finger_lane_[i].first != e.tfinger.fingerID) continue;
            lane = finger_lane_[i].second;
            finger_lane_.erase(finger_lane_.begin() + static_cast<std::ptrdiff_t>(i));
            break;
          }
        }
        InputEvent event;
        event.lane = lane;
        event.down = down;
        event.source = InputEvent::Source::Touch;
        event.event_ns = static_cast<std::int64_t>(e.tfinger.timestamp);
        event.recv_ns = recv_ns;
        event.x = e.tfinger.x;
        event.y = e.tfinger.y;
        on_input(ctx, event);
        break;
      }

      case SDL_EVENT_FINGER_MOTION: {
        if (on_input == nullptr) break;
        SDL_ConvertEventToRenderCoordinates(renderer_, &e);
        InputEvent event;
        event.motion = true;
        event.source = InputEvent::Source::Touch;
        event.event_ns = static_cast<std::int64_t>(e.tfinger.timestamp);
        event.recv_ns = recv_ns;
        event.x = e.tfinger.x;
        event.y = e.tfinger.y;
        on_input(ctx, event);

        // A finger that slides over the edge of its lane presses the lane on
        // the other side: it lets go of the one it was on and goes down on
        // the new one, at the time of this event. One thumb covers two lanes
        // that way, without lifting. The finger has to be a few pixels past
        // the edge, so that one resting on it does not flip between the two.
        int lane = -1;
        std::size_t index = 0;
        for (; index < finger_lane_.size(); ++index) {
          if (finger_lane_[index].first == e.tfinger.fingerID) {
            lane = finger_lane_[index].second;
            break;
          }
        }
        if (lane < 0) break;  // a finger that went down somewhere else
        const int moved = playfield_.lane_at(e.tfinger.x, lane, kSlideMargin);
        if (moved == lane) break;
        finger_lane_[index].second = moved;
        InputEvent release = event;
        release.motion = false;
        release.down = false;
        release.lane = lane;
        release.slide = true;
        on_input(ctx, release);
        InputEvent press = event;
        press.motion = false;
        press.down = true;
        press.lane = moved;
        press.slide = true;
        on_input(ctx, press);
        break;
      }

      case SDL_EVENT_MOUSE_BUTTON_DOWN:
      case SDL_EVENT_MOUSE_BUTTON_UP: {
        // Only the left button, and not the mouse events SDL synthesises for
        // a touch: one touch must not arrive as two clicks.
        if (e.button.button != SDL_BUTTON_LEFT || e.button.which == SDL_TOUCH_MOUSEID ||
            on_input == nullptr) {
          break;
        }
        const bool down = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        // Where the pointer is on the picture, in logical pixels: the
        // interface uses it, and so does the lane.
        SDL_ConvertEventToRenderCoordinates(renderer_, &e);
        int lane = -1;
        if (down) {
          lane = playfield_.lane_at(e.button.x);
          mouse_lane_.emplace_back(e.button.which, lane);
        } else {
          for (std::size_t i = 0; i < mouse_lane_.size(); ++i) {
            if (mouse_lane_[i].first != e.button.which) continue;
            lane = mouse_lane_[i].second;
            mouse_lane_.erase(mouse_lane_.begin() + static_cast<std::ptrdiff_t>(i));
            break;
          }
        }
        InputEvent event;
        event.lane = lane;
        event.down = down;
        event.source = InputEvent::Source::Mouse;
        event.event_ns = static_cast<std::int64_t>(e.button.timestamp);
        event.recv_ns = recv_ns;
        event.x = e.button.x;
        event.y = e.button.y;
        on_input(ctx, event);
        break;
      }

      case SDL_EVENT_MOUSE_MOTION: {
        if (on_input == nullptr) break;
        SDL_ConvertEventToRenderCoordinates(renderer_, &e);
        InputEvent event;
        event.motion = true;
        event.source = InputEvent::Source::Mouse;
        event.event_ns = static_cast<std::int64_t>(e.motion.timestamp);
        event.recv_ns = recv_ns;
        event.x = e.motion.x;
        event.y = e.motion.y;
        on_input(ctx, event);
        break;
      }

      case SDL_EVENT_MOUSE_WHEEL: {
        if (on_input == nullptr) break;
        SDL_ConvertEventToRenderCoordinates(renderer_, &e);
        InputEvent event;
        event.source = InputEvent::Source::Mouse;
        event.event_ns = static_cast<std::int64_t>(e.wheel.timestamp);
        event.recv_ns = recv_ns;
        event.x = e.wheel.mouse_x;
        event.y = e.wheel.mouse_y;
        // A wheel that reports fractions (a touch pad) still moves one step.
        int notches = e.wheel.integer_y;
        if (notches == 0 && e.wheel.y != 0.0f) {
          notches = e.wheel.y > 0.0f ? 1 : -1;
        }
        if (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) notches = -notches;
        event.wheel = notches;
        on_input(ctx, event);
        break;
      }

      case SDL_EVENT_WINDOW_FOCUS_LOST:
        // Keys and fingers held when focus goes away never send their release.
        finger_lane_.clear();
        mouse_lane_.clear();
        if (on_focus_lost != nullptr) on_focus_lost(ctx);
        break;

      case SDL_EVENT_WINDOW_FOCUS_GAINED:
        if (on_focus_gained != nullptr) on_focus_gained(ctx);
        break;

      default:
        break;
    }
  }
  return running_;
}

}  // namespace harker::platform
