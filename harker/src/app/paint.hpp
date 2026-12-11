#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "app/geometry.hpp"

namespace harker::app {

// The only place that talks to SDL_Renderer.
//
// Everything the program draws goes through a Paint: the startup menu, the
// playfield, the windows over it and the 3D console. Because there is one
// entry, the state of the renderer (the colour, the scale, the blend mode)
// is set in one place, and a new drawing primitive is added in one place.
//
// The coordinates are the logical pixels of the program, the ones the window
// is 1280 by 720 in. The window system scales them to the real window.
class Paint {
 public:
  Paint() = default;

  // Takes the renderer to draw on. This is where the state of the renderer is
  // set, so that no screen has to remember to put it back.
  void init(SDL_Renderer* renderer);

  // The renderer itself, for the few things that are not drawing: creating
  // and updating a texture, for instance.
  SDL_Renderer* renderer() const { return renderer_; }

  // How the next calls combine with what is already on the canvas.
  enum class Blend {
    Alpha,     // over it
    Add,       // light: can only make a pixel brighter
    Multiply,  // darkens what is there by the colour that is drawn
  };
  // For the drawing that involves no texture: the flat geometry. Stays until
  // the next call; `init` starts with Alpha.
  void set_blend(Blend blend);
  // For the drawing that involves a texture: a texture carries its own blend
  // mode, so it is the texture that is set. Stays until the next call.
  void set_texture_blend(SDL_Texture* texture, Blend blend);

  // The size of the current target in the units the drawing calls take. The
  // canvas is the logical pixels of the program; a render target may be
  // smaller, and whether the logical scale is applied to it is the renderer's
  // business. Whoever draws into a target asks for its size and draws in
  // that, so that the picture lands on the same pixels either way.
  SDL_FPoint target_size() const;

  // A texture to draw into, `width` by `height` logical pixels. Whoever gets
  // it owns it and has to destroy it.
  SDL_Texture* create_target(int width, int height);
  // Draws into `target` from now on; null draws into the window again. The
  // coordinates stay the logical pixels of the program.
  void set_target(SDL_Texture* target);

  // Fills the whole canvas.
  void clear(SDL_Color color);
  // A filled rectangle.
  void fill(const SDL_FRect& rect, SDL_Color color);
  // A rectangle drawn as a line of `thickness` pixels.
  void frame(const SDL_FRect& rect, SDL_Color color, float thickness = 1.0f);
  // Top and left in `top_left`, bottom and right in `bottom_right`: the
  // outline of a raised or a sunken surface.
  void ring(const SDL_FRect& rect, SDL_Color top_left, SDL_Color bottom_right);
  // A texture, stretched over the rectangle.
  void texture(SDL_Texture* texture, const SDL_FRect& destination);
  // A texture, taken from `source` and stretched over the rectangle.
  void texture(SDL_Texture* texture, const SDL_FRect& destination, const SDL_FRect& source);
  // Flat coloured geometry. The vertices carry their own colours, so a shape
  // can fade into the background.
  void geometry(const SDL_Vertex* vertices, int count);
  // The same, cut from a texture: each vertex names its place in the texture
  // and tints it with its own colour. A whole line of text is one call.
  void geometry(SDL_Texture* texture, const SDL_Vertex* vertices, int count);
  // SDL's built-in 8x8 font. It has ASCII only; the baked atlases are the
  // face of the program.
  void debug_text(float x, float y, float scale, SDL_Color color, std::string_view text);

  // How many calls the renderer was given since the last reset_draw_calls().
  // Every primitive counts the calls it makes itself (an outline is four
  // fills, so four calls), so a screen can report what a frame costs.
  std::uint64_t draw_calls() const { return draw_calls_; }
  void reset_draw_calls() { draw_calls_ = 0; }

  // Shapes as triangles, appended to a batch of vertices: a screen collects a
  // whole layer (every note, every lane) in one vector and hands it to
  // Paint::geometry in one call. The coordinates are the logical pixels of the
  // program, like everything else.

  // A filled rectangle.
  static void append_rect(std::vector<SDL_Vertex>& out, const SDL_FRect& rect, SDL_Color color);
  // A rectangle whose colour changes from its top edge to its bottom edge.
  static void append_fade(std::vector<SDL_Vertex>& out, const SDL_FRect& rect, SDL_Color top,
                   SDL_Color bottom);
  // A convex polygon with `count` corners (at most 32), in either direction:
  // the triangles come out clockwise. A slanted block and a triangle are
  // polygons of four and three corners.
  static void append_polygon(std::vector<SDL_Vertex>& out, const geometry::Vec2* corners,
                      std::size_t count, SDL_Color color);
  // The same, for a shape with a fixed number of corners.
  template <std::size_t N>
    static void append_polygon(std::vector<SDL_Vertex>& out, const std::array<geometry::Vec2, N>& corners,
                      SDL_Color color) {
    append_polygon(out, corners.data(), N, color);
  }
  // A quad with two corners at the top (a, b) and two at the bottom (d, c),
  // its colour `top` along the top edge and `bottom` along the bottom one.
  // The lanes and the bodies of the holds are quads in perspective.
  static void append_quad(std::vector<SDL_Vertex>& out, geometry::Vec2 a, geometry::Vec2 b,
                          geometry::Vec2 c, geometry::Vec2 d, SDL_Color top, SDL_Color bottom);
  // A soft disc: `color` at the middle and nothing at the rim. The glow of
  // a horizon.
  static void append_glow(std::vector<SDL_Vertex>& out, geometry::Vec2 centre, float radius,
                          SDL_Color color);
  // A straight line from `a` to `b`, `thickness` wide: a 1px rule, a divider.
  static void append_line(std::vector<SDL_Vertex>& out, geometry::Vec2 a, geometry::Vec2 b,
                   float thickness, SDL_Color color);

 private:
  SDL_Renderer* renderer_ = nullptr;
  std::uint64_t draw_calls_ = 0;
};

}  // namespace harker::app
