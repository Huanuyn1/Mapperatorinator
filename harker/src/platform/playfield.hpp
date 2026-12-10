#pragma once

namespace harker::platform {

// The layout of the lanes.
//
// The picture draws the lanes with it and the input code turns a touch into
// a lane number, so the two cannot drift apart: a finger on a lane is on the
// lane that is drawn under it.
//
// The lanes are flat: as wide at the top of the screen as at the judgement
// line. They are centred, with a gap between the two halves, so that the
// lanes of one hand sit next to each other.
struct Playfield {
  // The width of one lane in logical pixels, for a caller that has no say in
  // it. The program passes the width it draws with (Theme::Game::lane_width).
  static constexpr float kLaneWidth = 176.0f;
  // The gap between the two halves, for the same caller.
  static constexpr float kLaneGap = 88.0f;

  int width = 1280;  // logical width
  int lanes = 4;
  float lane_width = kLaneWidth;
  // The space between the lane `lanes / 2 - 1` and the lane `lanes / 2`.
  float lane_gap = kLaneGap;

  // The width of all the lanes and the gap between them.
  float field_width() const {
    return lane_width * static_cast<float>(lanes) + lane_gap;
  }

  // The left edge of the lane area.
  float field_x() const { return (static_cast<float>(width) - field_width()) / 2.0f; }

  // The left edge of one lane.
  float lane_x(int lane) const {
    const float x = field_x() + lane_width * static_cast<float>(lane);
    return lane >= lanes / 2 ? x + lane_gap : x;
  }

  // The lane under a horizontal position. A position in the gap or outside
  // the lane area belongs to the nearest lane. The edge between two lanes
  // belongs to the lane on the right.
  //
  // `stay` is the lane a finger is on. When it is given, the finger has to be
  // `margin` pixels past the edge of that lane before it counts as having
  // moved to another one, so that a finger resting on an edge does not flip
  // between two lanes.
  int lane_at(float x, int stay = -1, float margin = 0.0f) const {
    if (lanes <= 0) return 0;
    const int half = lanes / 2;
    const float rel = x - field_x();
    int lane = 0;
    if (rel >= field_width()) {
      lane = lanes - 1;
    } else if (rel >= lane_width * static_cast<float>(half) + lane_gap) {
      const int index = half + static_cast<int>((rel - lane_width * static_cast<float>(half) - lane_gap) /
                                                lane_width);
      lane = index < lanes ? index : lanes - 1;
    } else if (rel >= lane_width * static_cast<float>(half) + lane_gap / 2.0f) {
      lane = half;
    } else if (rel >= lane_width * static_cast<float>(half)) {
      lane = half - 1;
    } else if (rel > 0.0f) {
      const int index = static_cast<int>(rel / lane_width);
      lane = index < half ? index : half - 1;
    }

    if (stay >= 0 && stay < lanes && lane != stay && margin > 0.0f) {
      const float left = lane_x(lane);
      const float right = left + lane_width;
      // Past the edge of `stay` on the side of `lane`, and by `margin`.
      const bool moved = lane > stay ? x >= left + margin : x <= right - margin;
      if (!moved) return stay;
    }
    return lane;
  }
};

}  // namespace harker::platform
