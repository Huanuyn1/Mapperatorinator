#pragma once

#include "app/theme.hpp"
#include "platform/playfield.hpp"

namespace harker::app {

// The layout of the lanes, worked out from the theme. The picture draws the
// lanes with it and the input code maps a touch with it, so the two cannot
// drift apart: both go through here.
inline platform::Playfield make_playfield(const Theme::Layout::Game& game, int width, int lanes) {
  platform::Playfield field;
  field.width = width;
  field.lanes = lanes;
  field.lane_width = game.lane_width;
  field.lane_gap = game.lane_gap;
  return field;
}

}  // namespace harker::app
