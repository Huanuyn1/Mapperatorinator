// The mathematics of the shapes the picture is made of, without SDL.
//
// A screen says what shape it wants in the program's own coordinates, and
// Paint turns the points into vertices. Keeping the mathematics here means
// the app layer's tests, which link no SDL on purpose, can check it.
//
// Every shape comes out as triangles whose corners go clockwise on the
// screen, where y grows downwards. One direction for everything, whatever
// order the caller passes its corners in.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace harker::app::geometry {

// A point, in the logical pixels of the program.
struct Vec2 {
  float x = 0.0f;
  float y = 0.0f;

  friend constexpr bool operator==(const Vec2& a, const Vec2& b) = default;
};

// The area of the polygon `corners`, with its sign: positive when the
// corners go clockwise on the screen, negative when they go the other way.
// Fewer than three corners have no area.
inline float signed_area(const Vec2* corners, std::size_t count) {
  if (corners == nullptr || count < 3) return 0.0f;
  float twice = 0.0f;
  for (std::size_t i = 0; i < count; ++i) {
    const Vec2& a = corners[i];
    const Vec2& b = corners[(i + 1) % count];
    twice += a.x * b.y - b.x * a.y;
  }
  return twice / 2.0f;
}

// The triangles of a convex polygon: a fan from its first corner, so
// `count - 2` triangles and `3 * (count - 2)` points in `out`, which has to
// have room for them. Corners in either direction: the triangles come out
// clockwise, and the same corners passed the other way round give the very
// same points in the same order. Returns how many points were written, and
// writes nothing for fewer than three corners.
inline std::size_t convex_triangles(const Vec2* corners, std::size_t count, Vec2* out) {
  if (corners == nullptr || out == nullptr || count < 3) return 0;
  std::size_t written = 0;
  const auto triangle = [&](const Vec2& a, const Vec2& b, const Vec2& c) {
    out[written++] = a;
    out[written++] = b;
    out[written++] = c;
  };
  if (signed_area(corners, count) >= 0.0f) {
    for (std::size_t i = 1; i + 1 < count; ++i) triangle(corners[0], corners[i], corners[i + 1]);
  } else {
    // The same fan, taken from the first corner round the other way.
    for (std::size_t i = count - 1; i >= 2; --i) triangle(corners[0], corners[i], corners[i - 1]);
  }
  return written;
}

// The six points of a straight line from `a` to `b` that is `thickness`
// wide: one quad, clockwise from its top left corner. A line with no length
// is a point.
inline std::array<Vec2, 6> line_quad(Vec2 a, Vec2 b, float thickness) {
  const float dx = b.x - a.x;
  const float dy = b.y - a.y;
  const float length = std::sqrt(dx * dx + dy * dy);
  // Half the width, square to the line and on the side that is downwards
  // when the line runs to the right.
  Vec2 side{};
  if (length > 0.0f) {
    const float half = std::max(thickness, 0.0f) / (2.0f * length);
    side = Vec2{-dy * half, dx * half};
  }
  const Vec2 top_left{a.x - side.x, a.y - side.y};
  const Vec2 top_right{b.x - side.x, b.y - side.y};
  const Vec2 bottom_right{b.x + side.x, b.y + side.y};
  const Vec2 bottom_left{a.x + side.x, a.y + side.y};
  return {top_left, top_right, bottom_right, top_left, bottom_right, bottom_left};
}

// The four corners of a block with both ends cut at the same slant, so that
// it is a parallelogram: clockwise from its top left corner. The block
// fills the rectangle `width` by `height` whose top left corner is
// `top_left`; each end is cut in by `cut` at the top, which is the
// rectangle's height for a cut at 45 degrees. A cut wider than half the
// block would make the ends cross, so it is held to that.
inline std::array<Vec2, 4> cut_block(Vec2 top_left, float width, float height, float cut) {
  const float slant = std::clamp(cut, 0.0f, std::max(width, 0.0f) / 2.0f);
  return {
      Vec2{top_left.x + slant, top_left.y},
      Vec2{top_left.x + width, top_left.y},
      Vec2{top_left.x + width - slant, top_left.y + height},
      Vec2{top_left.x, top_left.y + height},
  };
}

// The three corners of a solid triangle that points right, clockwise from
// its top left corner: the mark of the selected item.
inline std::array<Vec2, 3> triangle_right(Vec2 top_left, float width, float height) {
  return {
      Vec2{top_left.x, top_left.y},
      Vec2{top_left.x + width, top_left.y + height / 2.0f},
      Vec2{top_left.x, top_left.y + height},
  };
}

}  // namespace harker::app::geometry
