#include "app/environment.hpp"

#include "platform/host_time.hpp"

namespace harker::app {

void Environment::init(SDL_Renderer* renderer, int width, int height) {
  renderer_ = renderer;
  width_ = width;
  height_ = height;
  paint_.init(renderer);
  resources_.init(renderer);
}

std::int64_t Environment::now_ns() const { return platform::host_now_ns(); }

void Environment::set_screen(Screen* screen) { screen_ = screen; }

void Environment::push_modal(Screen* screen) { modals_.push_back(screen); }

void Environment::pop_modal() {
  if (!modals_.empty()) modals_.pop_back();
}

void Environment::clear_modals() { modals_.clear(); }

void Environment::update() {
  frame_now_ns_ = now_ns();
  frame_time_taken_ = true;
}

void Environment::draw() {
  if (renderer_ == nullptr) return;
  paint_.reset_draw_calls();
  // The time the frame is drawn at is the one update() took. A draw with no
  // update before it (a tool that only draws) takes its own.
  if (!frame_time_taken_) frame_now_ns_ = now_ns();
  frame_time_taken_ = false;
  Frame frame{paint_, theme_, resources_, frame_now_ns_, width_, height_};
  if (screen_ != nullptr) screen_->draw(frame);
  // Each window is drawn after the one it lies over.
  for (Screen* modal : modals_) modal->draw(frame);
}

void Environment::present() {
  if (renderer_ != nullptr) SDL_RenderPresent(renderer_);
}

bool Environment::dispatch(const platform::InputEvent& event) {
  // The window on top takes the input; the screen underneath only gets it
  // when no window is up.
  if (!modals_.empty()) {
    Screen* modal = modals_.back();
    return modal->handle_event(event);
  }
  if (screen_ != nullptr) return screen_->handle_event(event);
  return false;
}

}  // namespace harker::app
