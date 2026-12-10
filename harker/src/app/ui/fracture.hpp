// A block that breaks into pieces and flies apart.
//
// The selected block of the menu does it when it is confirmed, and a note
// does it when it is hit: one motion, two places. The block is cut by
// straight lines; the two halves of the first cut are two colours and slide
// apart along it, as if they were from different places, and then every
// piece flies straight out from the middle at constant speed and shrinks
// linearly to nothing. The cuts themselves cross the whole picture for the
// first third of the break. There is no easing.
//
// The cuts come from a generator with a fixed seed, so the same block always
// breaks the same way.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "app/geometry.hpp"
#include "app/paint.hpp"

namespace harker::app::ui {

// The pieces of the block that fills `rect`, its ends cut in by `cut` (0 for
// a plain rectangle), at `t` of its break: 0 is the whole block and 1 is
// gone. `pieces` convex pieces fly straight out from the middle, `travel`
// far by the time they are gone, and shrink to nothing on the way.
//
// `color` is for the pieces on one side of the first cut and `other` for
// those on the other side; `slash` is the colour of the cuts, which reach
// `slash_reach` pixels each way from the middle of the block.
//
// It is a function of its arguments and keeps nothing, so a screen that
// must not hold state between frames can draw a break of its own.
void fracture(std::vector<SDL_Vertex>& out, const SDL_FRect& rect, float cut, float t, int pieces,
              float travel, float slash_reach, SDL_Color color, SDL_Color other, SDL_Color slash);

// A break that began at a moment and is over after a while.
class Fracture {
 public:
  // How long the break of a menu block lasts.
  static constexpr std::int64_t kMenuDurationNs = 260'000'000;

  // Breaks the block that fills `rect` into `pieces` pieces, at `now_ns`.
  void start(const SDL_FRect& rect, float cut, std::int64_t now_ns, std::int64_t duration_ns,
             int pieces, float travel, float slash_reach);
  // Whether a break began and is not over at `now_ns`.
  bool active(std::int64_t now_ns) const;
  // How far the break has got at `now_ns`: 0 at the start, 1 when it is over.
  float progress(std::int64_t now_ns) const;
  // The pieces as they are at `now_ns`, appended to `out`. Returns whether
  // the break is still going.
  bool append(std::vector<SDL_Vertex>& out, SDL_Color color, SDL_Color other, SDL_Color slash,
              std::int64_t now_ns) const;
  void clear() { started_ = false; }

 private:
  SDL_FRect rect_ = {};
  float cut_ = 0.0f;
  int pieces_ = 0;
  float travel_ = 0.0f;
  float slash_reach_ = 0.0f;
  std::int64_t start_ns_ = 0;
  std::int64_t duration_ns_ = 1;
  bool started_ = false;
};

}  // namespace harker::app::ui
