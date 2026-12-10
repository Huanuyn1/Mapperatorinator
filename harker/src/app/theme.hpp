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
    // The judgements, by brightness: the brightest is the best. MISS is the
    // accent, and the only judgement with a colour.
    SDL_Color grade_perfect = {0xff, 0xff, 0xff, 255};
    SDL_Color grade_great = {0xb0, 0xaa, 0xc8, 255};
    SDL_Color grade_good = {0x6b, 0x62, 0x88, 255};
    SDL_Color grade_miss = {0xe8, 0x44, 0x3a, 255};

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
      // Where the lanes start, under the heads-up display.
      float field_top = 88.0f;
      // The judgement line: a note is on time when its middle is here. Below it
      // is the hit zone, down to the bottom of the picture.
      float judge_y = 624.0f;
      // How far a note comes in one second at scroll speed 1, in pixels. Only
      // the picture moves; the judgement uses time, not position.
      float pixels_per_second = 400.0f;
      // How long a note is on the field at scroll speed 1. A note further away
      // than this is not drawn.
      SongTime draw_ahead = 1'000'000;
      // A note: a rounded bar this high, this far in from the edges of its
      // lane, The body of a hold is narrower.
      float note_height = 30.0f;
      float note_inset = 10.0f;
      float hold_inset = 30.0f;
      // How far past the judgement line a note is still drawn, fading out.
      float progress_height = 4.0f;
    } game;

  } layout;
};

// The theme the program starts with.
const Theme& default_theme();

}  // namespace harker::app
