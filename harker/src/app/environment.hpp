#pragma once

#include <SDL3/SDL.h>

#include <vector>

#include "app/paint.hpp"
#include "app/resources.hpp"
#include "app/screen.hpp"
#include "app/theme.hpp"

namespace harker::app {

// The environment the screens are drawn in.
//
// It owns everything that belongs to the picture and not to any one screen:
// the renderer, the size of the canvas, the theme, the fonts and the
// pictures, the clock, the stack of screens that are up, and the presenting
// of the frame.
//
// Because there is one environment, a change to the look is a change to the
// theme, and a change to the way things are drawn is a change to the Paint.
// It is not a change in every screen that has to be made to match.
class Environment {
 public:
  Environment() = default;

  // Takes the renderer and the size of the canvas. Loads the fonts and the
  // pictures.
  void init(SDL_Renderer* renderer, int width, int height);

  Theme& theme() { return theme_; }
  const Theme& theme() const { return theme_; }
  Resources& resources() { return resources_; }
  Paint& paint() { return paint_; }

  int width() const { return width_; }
  int height() const { return height_; }

  // The clock of the program, in nanoseconds.
  std::int64_t now_ns() const;

  // The screen that fills the canvas, and the windows that lie over it.
  void set_screen(Screen* screen);
  void push_modal(Screen* screen);
  void pop_modal();
  void clear_modals();
  Screen* screen() const { return screen_; }

  // Takes the time of the frame. The frame that follows is drawn at it, so
  // that everything in one frame sees the same instant.
  void update();
  // Draws the screen and the windows over it.
  void draw();
  // Puts the frame on the screen. Only here: no screen presents itself.
  void present();
  // Gives an input event to the window on top, or to the screen when there
  // is none. Returns true when the event was used.
  bool dispatch(const platform::InputEvent& event);

 private:
  SDL_Renderer* renderer_ = nullptr;
  int width_ = 1280;
  int height_ = 720;
  Theme theme_ = default_theme();
  Resources resources_;
  Paint paint_;
  Screen* screen_ = nullptr;
  std::vector<Screen*> modals_;
  // The time of the frame, taken by update() and used by the draw after it.
  std::int64_t frame_now_ns_ = 0;
  bool frame_time_taken_ = false;
};

}  // namespace harker::app
