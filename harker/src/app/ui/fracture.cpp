#include "app/ui/fracture.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace harker::app::ui {
namespace {

// The fixed seed of the cuts: the same block always breaks the same way.
constexpr std::uint32_t kSeed = 0x5eed1234u;

class Random {
 public:
  float next() {
    state_ = state_ * 1664525u + 1013904223u;
    return static_cast<float>(state_ >> 8) / 16777216.0f;  // 0 to 1
  }

 private:
  std::uint32_t state_ = kSeed;
};

// One piece: its corners relative to its own middle, and where it goes.
struct Piece {
  std::vector<geometry::Vec2> corners;
  geometry::Vec2 centre;
  geometry::Vec2 velocity;
  float side = 1.0f;  // which side of the first cut it is on
};

// A block cut into pieces, and the directions it was cut in.
struct Pieces {
  std::vector<Piece> pieces;
  std::vector<std::array<float, 2>> cuts;  // (cos, sin) of every cut
  geometry::Vec2 centre;
};

// The middle of a convex polygon: the average of its corners.
geometry::Vec2 middle_of(const std::vector<geometry::Vec2>& corners) {
  geometry::Vec2 sum;
  for (const geometry::Vec2& corner : corners) {
    sum.x += corner.x;
    sum.y += corner.y;
  }
  const float count = static_cast<float>(corners.size());
  return geometry::Vec2{sum.x / count, sum.y / count};
}

// The part of a convex polygon on one side of a line through `point` with
// the direction (cos, sin): `side` is +1 for one side, -1 for the other.
// Straight edges only, so the result is convex too.
std::vector<geometry::Vec2> clip(const std::vector<geometry::Vec2>& corners,
                                 geometry::Vec2 point, float cos, float sin, float side) {
  std::vector<geometry::Vec2> out;
  const auto distance = [&](const geometry::Vec2& p) {
    return ((p.x - point.x) * sin - (p.y - point.y) * cos) * side;
  };
  for (std::size_t i = 0; i < corners.size(); ++i) {
    const geometry::Vec2& a = corners[i];
    const geometry::Vec2& b = corners[(i + 1) % corners.size()];
    const float da = distance(a);
    const float db = distance(b);
    if (da >= 0.0f) out.push_back(a);
    if ((da >= 0.0f) != (db >= 0.0f)) {
      const float t = da / (da - db);
      out.push_back(geometry::Vec2{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
    }
  }
  return out;
}

// Cuts the block into `pieces` convex pieces and gives each its way out.
Pieces break_block(const SDL_FRect& rect, float cut, int pieces, float travel) {
  Random random;
  Pieces out;
  out.centre = geometry::Vec2{rect.x + rect.w / 2.0f, rect.y + rect.h / 2.0f};
  // The block, as one convex polygon.
  const auto block = geometry::cut_block(geometry::Vec2{rect.x, rect.y}, rect.w, rect.h, cut);
  std::vector<std::vector<geometry::Vec2>> parts = {
      std::vector<geometry::Vec2>(block.begin(), block.end())};
  // Each cut goes through the middle of the largest piece that is left, so
  // it always makes two pieces, and the count is the one that was asked for.
  while (static_cast<int>(parts.size()) < pieces) {
    std::size_t largest = 0;
    for (std::size_t i = 1; i < parts.size(); ++i) {
      if (std::fabs(geometry::signed_area(parts[i].data(), parts[i].size())) >
          std::fabs(geometry::signed_area(parts[largest].data(), parts[largest].size()))) {
        largest = i;
      }
    }
    const geometry::Vec2 middle = middle_of(parts[largest]);
    const float angle = random.next() * 3.14159265f;
    const float cos = std::cos(angle);
    const float sin = std::sin(angle);
    std::vector<geometry::Vec2> left = clip(parts[largest], middle, cos, sin, 1.0f);
    std::vector<geometry::Vec2> right = clip(parts[largest], middle, cos, sin, -1.0f);
    if (left.size() < 3 || right.size() < 3) break;  // cannot happen for a convex piece
    parts[largest] = std::move(left);
    parts.push_back(std::move(right));
    out.cuts.push_back({cos, sin});
  }

  const float first_cos = out.cuts.empty() ? 1.0f : out.cuts[0][0];
  const float first_sin = out.cuts.empty() ? 0.0f : out.cuts[0][1];
  for (const std::vector<geometry::Vec2>& part : parts) {
    Piece piece;
    piece.centre = middle_of(part);
    const float dx = piece.centre.x - out.centre.x;
    const float dy = piece.centre.y - out.centre.y;
    const float length = std::sqrt(dx * dx + dy * dy);
    // Straight out from the middle of the block; a piece in the middle
    // itself goes whichever way the seed says.
    const float fallback = random.next() * 6.2831853f;
    const float ux = length > 0.5f ? dx / length : std::cos(fallback);
    const float uy = length > 0.5f ? dy / length : std::sin(fallback);
    const float speed = travel * (0.6f + 0.4f * random.next());
    piece.velocity = geometry::Vec2{ux * speed, uy * speed};
    // Which side of the first cut: the two sides are two colours, and slide
    // along the cut in opposite directions.
    piece.side = (dx * first_sin - dy * first_cos) >= 0.0f ? 1.0f : -1.0f;
    for (const geometry::Vec2& corner : part) {
      piece.corners.push_back(geometry::Vec2{corner.x - piece.centre.x, corner.y - piece.centre.y});
    }
    out.pieces.push_back(std::move(piece));
  }
  return out;
}

}  // namespace

void fracture(std::vector<SDL_Vertex>& out, const SDL_FRect& rect, float cut, float t, int pieces,
              float travel, float slash_reach, SDL_Color color, SDL_Color other, SDL_Color slash) {
  if (t < 0.0f || t >= 1.0f) return;
  const Pieces broken = break_block(rect, cut, pieces, travel);
  // Linear: the piece is at `t` of its way out and `1 - t` of its size. The
  // two sides of the first cut are at full slide a quarter of the way in.
  const float scale = 1.0f - t;
  const float slide = travel * 0.4f * std::min(t * 4.0f, 1.0f);
  const float along_x = broken.cuts.empty() ? 0.0f : broken.cuts[0][0];
  const float along_y = broken.cuts.empty() ? 0.0f : broken.cuts[0][1];
  for (const Piece& piece : broken.pieces) {
    std::vector<geometry::Vec2> corners;
    corners.reserve(piece.corners.size());
    const float ox = piece.centre.x + piece.velocity.x * t + along_x * piece.side * slide;
    const float oy = piece.centre.y + piece.velocity.y * t + along_y * piece.side * slide;
    for (const geometry::Vec2& corner : piece.corners) {
      corners.push_back(geometry::Vec2{ox + corner.x * scale, oy + corner.y * scale});
    }
    Paint::append_polygon(out, corners.data(), corners.size(), piece.side > 0.0f ? color : other);
  }
  // The cuts themselves: straight lines across the whole picture, there at
  // once and thinning to nothing by a third of the way.
  if (t < 1.0f / 3.0f) {
    const float thick = std::max(3.0f * (1.0f - t * 3.0f), 0.5f);
    for (std::size_t i = 0; i < broken.cuts.size() && i < 2; ++i) {
      const std::array<float, 2>& direction = broken.cuts[i];
      const geometry::Vec2 far{broken.centre.x + direction[0] * slash_reach,
                               broken.centre.y + direction[1] * slash_reach};
      const geometry::Vec2 near{broken.centre.x - direction[0] * slash_reach,
                                broken.centre.y - direction[1] * slash_reach};
      Paint::append_line(out, near, far, thick, slash);
    }
  }
}

void Fracture::start(const SDL_FRect& rect, float cut, std::int64_t now_ns,
                     std::int64_t duration_ns, int pieces, float travel, float slash_reach) {
  rect_ = rect;
  cut_ = cut;
  pieces_ = pieces;
  travel_ = travel;
  slash_reach_ = slash_reach;
  start_ns_ = now_ns;
  duration_ns_ = duration_ns > 0 ? duration_ns : 1;
  started_ = true;
}

bool Fracture::active(std::int64_t now_ns) const {
  return started_ && now_ns - start_ns_ < duration_ns_;
}

float Fracture::progress(std::int64_t now_ns) const {
  if (!started_) return 1.0f;
  return static_cast<float>(now_ns - start_ns_) / static_cast<float>(duration_ns_);
}

bool Fracture::append(std::vector<SDL_Vertex>& out, SDL_Color color, SDL_Color other,
                      SDL_Color slash, std::int64_t now_ns) const {
  if (!active(now_ns)) return false;
  fracture(out, rect_, cut_, progress(now_ns), pieces_, travel_, slash_reach_, color, other, slash);
  return true;
}

}  // namespace harker::app::ui
