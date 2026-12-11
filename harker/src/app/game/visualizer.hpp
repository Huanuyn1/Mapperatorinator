// The picture behind the road: what the music looks like.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <vector>

#include "app/game/spectrum.hpp"
#include "app/paint.hpp"
#include "app/theme.hpp"

namespace harker::app::game {

// A feedback buffer behind the road, the way the classic Windows Media
// Player effects (Alchemy and its sisters in the Ambience family) work:
// every frame the last frame is drawn again through a warp that pulls the
// picture towards one point and turns it a little, dimmed and grained, and
// new ink is added on top.
//
// The ink is the music itself, so that what is seen is what is heard: a ray
// for each band of the spectrum on each side, as long as the band is loud,
// and a ring whose radius is the waveform. The buffer is small and is scaled
// up, which softens it and makes it cheap: one warped mesh, one pass of
// grain and a few dozen lines into a 480x270 target, and one stretched copy
// onto the canvas.
class Visualizer {
 public:
  Visualizer() = default;
  ~Visualizer();
  Visualizer(const Visualizer&) = delete;
  Visualizer& operator=(const Visualizer&) = delete;

  // Steps the picture `dt` seconds on and draws it over the whole canvas,
  // additively. A `dt` of 0 leaves the picture exactly as it is, so that it
  // stands still while the song does. `ink` is how much ink is added, 0 to
  // 1: with no music there is none, and what is left of the picture fades
  // away. `level` 0 draws nothing, 1 is the light version, 2 the full one.
  // (`sun_x`, `sun_y`) is where the picture converges, in logical pixels, and
  // `spread` how far from it, to either side, the rays start.
  void draw(Paint& paint, const Theme::Color::Vapor& v, const Spectrum& spectrum, float dt,
            float ink, int level, float sun_x, float sun_y, float spread, int width, int height);

  // Forgets the picture: the next frame starts from nothing.
  void clear();

 private:
  // Makes the buffers for `level`, when they are not there yet or the level
  // has changed.
  void ensure(Paint& paint, int level);

  SDL_Texture* front_ = nullptr;  // the last frame
  SDL_Texture* back_ = nullptr;   // the one being drawn
  SDL_Texture* grain_ = nullptr;
  int level_ = 0;
  bool forget_ = true;
  // Time since the grain was last drawn.
  float grain_clock_ = 0.0f;
  // The warp as triangles. Every vertex is drawn where it is and takes its
  // colour from where the last frame has moved to; `node_of_` says which
  // point of the grid it is, so that only the colours change from frame to
  // frame.
  std::vector<SDL_Vertex> mesh_;
  std::vector<SDL_Vertex> grain_mesh_;
  std::vector<std::uint16_t> node_of_;
  std::vector<SDL_FPoint> nodes_;  // the grid, 0 to 1 across the canvas
  std::vector<SDL_FPoint> moved_;  // per grid point: where the last frame is
  std::vector<SDL_Vertex> ink_;   // what is added to the buffer: the trail
  std::vector<SDL_Vertex> rays_;  // the same, drawn onto the canvas: the music now
};

}  // namespace harker::app::game
