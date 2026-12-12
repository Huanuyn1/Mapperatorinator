#pragma once

#include <SDL3/SDL.h>

#include <array>

#include "core/chart.hpp"

// Every colour and every size the picture uses.
//
// This is the one place a look is defined. The menu, the playfield, the pause
// window and the 3D console all read their colours from here, so a new style
// is one edit in this file instead of one edit per screen. The values that are
// in here now are the ones the program has always drawn: moving them here
// changed no pixel.
//
// The two kinds of value live apart: `color` is every colour, `layout` is
// every size. A restyle changes the colours and leaves the sizes, which the
// picture and the input share, where they are.
//
// The colours are plain data, not constants, so a theme can also be built at
// run time (a second palette, a high-contrast mode) without touching the
// screens that use it.

namespace harker::app {

struct Theme {
  // Every colour the picture uses: the palette of a terminal (after
  // twigoo.cn: deep navy, cool white, amber and mint), the block of what is
  // selected, and the four colours of the lanes. The screens read them from
  // here and have no colour of their own.
  struct Color {
    SDL_Color accent = {0xff, 0xb4, 0x54, 255};        // amber: the block of what is selected
    SDL_Color accent_2 = {0x46, 0xe8, 0xc0, 255};      // mint: where the block fades to

    // The terminal: everything the screens show is text in these colours on
    // the background of a cathode-ray tube. One lane colour per virtual
    // lane, in the bright tones of a terminal's sixteen.
    struct Term {
      SDL_Color background = {0x07, 0x0a, 0x15, 255};
      SDL_Color surface = {0x0c, 0x10, 0x20, 255};
      SDL_Color surface_2 = {0x13, 0x18, 0x32, 255};
      SDL_Color border = {0x24, 0x2d, 0x4c, 255};
      SDL_Color text = {0xd8, 0xe4, 0xf2, 255};     // what is read
      SDL_Color bright = {0xff, 0xff, 0xff, 255};
      SDL_Color dim = {0x94, 0xa7, 0xc4, 255};      // second rank
      SDL_Color muted = {0x57, 0x6a, 0x8c, 255};    // what is only there to be seen
      SDL_Color cyan = {0x46, 0xe8, 0xc0, 255};     // mint: paths and values
      SDL_Color amber = {0xff, 0xb4, 0x54, 255};    // the accent: prompts, progress
      SDL_Color red = {0xff, 0x6a, 0x7a, 255};      // what went wrong
      SDL_Color white = {0xff, 0xf6, 0xe6, 255};
      // The backdrop: the faint grid, and the top and bottom of the gradient
      // the screen is cleared to.
      SDL_Color grid = {0x92, 0xac, 0xff, 0x0e};
      SDL_Color bg_top = {0x1a, 0x10, 0x33, 255};    // deep violet, at the top
      SDL_Color bg_bottom = {0x07, 0x0a, 0x15, 255};  // the screen's own colour
    } term;
    std::array<SDL_Color, kGameLanes> lane = {{
        {0x46, 0xe8, 0xc0, 255},  // mint
        {0x5c, 0xa8, 0xff, 255},  // blue
        {0xff, 0xb4, 0x54, 255},  // amber
        {0xff, 0x5c, 0xd0, 255},  // magenta
    }};

    // The playfield's own palette. It is the terminal's colours (deep navy,
    // cool white, amber and mint, the four lanes) with a vaporwave dusk
    // painted in them: the sun goes from amber to magenta behind a road of
    // the screen's own navy. The menu reads `term`; nothing outside `game/`
    // reads these.
    struct Vapor {
      // The sky, from the top of the picture down to the far end of the road.
      // The road reaches the top of the picture, so there is none to see
      // unless the road is made shorter.
      SDL_Color sky_top = {0x1a, 0x10, 0x33, 255};      // the terminal's deep violet
      SDL_Color sky_mid = {0x12, 0x0d, 0x26, 255};
      SDL_Color sky_low = {0x0b, 0x0b, 0x1c, 255};
      SDL_Color sky_horizon = {0x07, 0x0a, 0x15, 255};  // the screen's own colour
      // The floor, from the far end of the road to the bottom of the picture.
      SDL_Color floor_far = {0x07, 0x0a, 0x15, 255};
      SDL_Color floor_near = {0x04, 0x06, 0x0e, 255};
      // The sun: from its top to its bottom, and the glow around it. It lies
      // behind the road, which dims it.
      SDL_Color sun_top = {0xff, 0xc0, 0x70, 255};      // amber
      SDL_Color sun_mid = {0xff, 0x7a, 0x90, 255};      // rose
      SDL_Color sun_low = {0xff, 0x5c, 0xd0, 255};      // magenta
      SDL_Color halo = {0x6a, 0x4c, 0xc8, 255};         // violet
      // The grid on the floor: the lines across it, and the lines along it.
      SDL_Color grid_across = {0x57, 0x6a, 0x8c, 255};
      SDL_Color grid_along = {0x3a, 0x46, 0x6e, 255};
      // The road: the glass it is made of, and its two rails.
      SDL_Color glass = {0x0c, 0x10, 0x20, 255};
      SDL_Color rail_left = {0x46, 0xe8, 0xc0, 255};    // mint
      SDL_Color rail_right = {0xff, 0xb4, 0x54, 255};   // amber
      // The lanes, left to right: the terminal's four.
      std::array<SDL_Color, kGameLanes> lane = {{
          {0x46, 0xe8, 0xc0, 255},  // mint
          {0x5c, 0xa8, 0xff, 255},  // blue
          {0xff, 0xb4, 0x54, 255},  // amber
          {0xff, 0x5c, 0xd0, 255},  // magenta
      }};
      // The notes: one colour for all four lanes, and the sunset's own
      // colours (the sun's three) from the top of a note to the bottom.
      // Four saturated colours at once is what the eye reads as cheap; one
      // note that is a piece of the sunset reads as part of the picture.
      // The lanes are told apart by where they are, not by their colour.
      SDL_Color note = {0xff, 0x5c, 0xd0, 255};  // magenta, the sun's last colour
      // The judgements, by brightness: the brightest is the best, and MISS is
      // the only one with a colour.
      SDL_Color grade_perfect = {0xff, 0xff, 0xff, 255};
      SDL_Color grade_great = {0xb0, 0xaa, 0xc8, 255};
      SDL_Color grade_good = {0x85, 0x7c, 0xa6, 255};
      SDL_Color grade_miss = {0xe8, 0x44, 0x3a, 255};
      // The words and the numbers: what is read, what is second rank, and the
      // grey of a note that was missed.
      SDL_Color text = {0xd8, 0xe4, 0xf2, 255};
      SDL_Color dim = {0x94, 0xa7, 0xc4, 255};
      SDL_Color dead = {0x57, 0x6a, 0x8c, 255};
      // The ink of the visualizer, from the bass to the treble.
      std::array<SDL_Color, 3> ink = {{
          {0xff, 0xb4, 0x54, 255},  // amber
          {0x46, 0xe8, 0xc0, 255},  // mint
          {0x5c, 0xa8, 0xff, 255},  // blue
      }};
    } vapor;
  } color;

  // Every size the picture uses, in logical pixels.
  struct Layout {
    // The sizes of the playfield. These are data like the colours: a new
    // layout is an edit here, not an edit to the screen.
    struct Game {
      // The lanes. `lane_width` is one lane; `lane_gap` is the space between
      // the two lanes of the left hand and the two of the right hand. The
      // input code maps a touch with the same numbers.
      float lane_width = 176.0f;
      float lane_gap = 88.0f;
      // Where the lanes start: the far end of the road. It is at the top of
      // the picture, so that the road fills the screen from top to bottom.
      float field_top = 0.0f;
      // The judgement line: a note is on time when its middle is here. Below it
      // is the hit zone, down to the bottom of the picture.
      float judge_y = 624.0f;
      // How wide the road is at its far end, as a share of its width at the
      // judgement line.
      float far_scale = 0.5f;
      // The sun behind the far end of the road: how far its middle is below
      // the top of the picture, and its radius.
      float sun_y = 150.0f;
      float sun_radius = 200.0f;
      // How far down the picture the rays of the visualizer start, beside
      // the road.
      float rays_y = 200.0f;
      // How often a line crosses the floor, in seconds of song time.
      float floor_line_seconds = 0.5f;
      // How far a note comes in one second at scroll speed 1, in pixels. Only
      // the picture moves; the judgement uses time, not position.
      float pixels_per_second = 400.0f;
      // How long a note is on the field at scroll speed 1. A note further away
      // than this is not drawn.
      SongTime draw_ahead = 1'000'000;
      // A note: a square-cornered bar this high, this far in from the edges
      // of its lane, The body of a hold is narrower.
      float note_height = 64.0f;
      float note_inset = 6.0f;
      float hold_inset = 30.0f;
      // How far past the judgement line a note is still drawn, fading out.
      float progress_height = 4.0f;
    } game;

  } layout;
};

// The theme the program starts with.
const Theme& default_theme();

}  // namespace harker::app
