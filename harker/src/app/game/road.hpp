// The perspective of the field.
//
// Below the judgement line the lanes are the flat columns the input code
// maps a touch with. Above it they narrow towards a vanishing point over the
// picture, so that a note far away is small and one that is nearly due is
// full size. Only the picture is in perspective; the lanes a touch lands in
// do not change.
#pragma once

namespace harker::app::game {

struct Road {
  float centre = 0.0f;     // the middle of the picture
  float field_top = 0.0f;  // where the far end of the road is drawn
  float judge_y = 0.0f;    // the judgement line
  float vanish_y = 0.0f;   // above the picture
  float camera = 1.0f;     // how far the eye is from the judgement line, in road units

  // `far_scale` is how wide the road is at its far end as a share of its
  // width at the line; `ahead` is how many road units the far end is away.
  static Road make(float width, float field_top, float judge_y, float far_scale, float ahead) {
    Road road;
    road.centre = width / 2.0f;
    road.field_top = field_top;
    road.judge_y = judge_y;
    road.vanish_y = (field_top - judge_y * far_scale) / (1.0f - far_scale);
    road.camera = far_scale * ahead / (1.0f - far_scale);
    return road;
  }

  // How wide the road is at `depth` road units beyond the line, as a share
  // of its width at the line. Depth 0 is the line; nearer is negative, and
  // has to stay above -camera.
  float scale_at(float depth) const { return camera / (camera + depth); }
  // The height on the screen of a depth.
  float y_of(float depth) const { return vanish_y + (judge_y - vanish_y) * scale_at(depth); }
  // Where the point `x` of the line is at a depth.
  float x_of(float x, float depth) const { return centre + (x - centre) * scale_at(depth); }
};

}  // namespace harker::app::game
