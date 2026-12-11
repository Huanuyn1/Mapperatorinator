#pragma once

#include <SDL3/SDL.h>

#include <string>

#include "app/font.hpp"

namespace harker::app {

// Where the assets live: the HARKER_ASSETS environment variable, then the
// directory compiled into the program, then the one next to the executable.
// An empty string means there are none.
std::string asset_dir();

// The fonts of the program, loaded once and kept.
//
// One owner for the assets: the menu, the windows over the game and the
// playfield all draw with the same faces. Before this existed, the menu and
// the pause window each loaded their own copy of the same atlas.
class Resources {
 public:
  // Which face a caller wants.
  enum class Face { Mono, Bold, Regular, Hud, Judge, Combo };

  Resources() = default;
  ~Resources();
  Resources(const Resources&) = delete;
  Resources& operator=(const Resources&) = delete;

  // Loads the faces from the assets directory. Whatever is missing is left
  // out and the program still works: a face without an atlas falls back to
  // SDL's built-in font.
  void init(SDL_Renderer* renderer);

  // The face of the terminal: the monospaced one.
  const Font& mono() const { return fonts_[static_cast<std::size_t>(Face::Mono)]; }
  // The face of the title bars.
  const Font& bold() const { return fonts_[static_cast<std::size_t>(Face::Bold)]; }
  // The face of ordinary text.
  const Font& regular() const { return fonts_[static_cast<std::size_t>(Face::Regular)]; }
  // The playfield's faces: smoothed, at three sizes. The heads-up display
  // and the song title, the word of a judgement, and the digits of the combo.
  const Font& hud() const { return fonts_[static_cast<std::size_t>(Face::Hud)]; }
  const Font& judge() const { return fonts_[static_cast<std::size_t>(Face::Judge)]; }
  const Font& combo() const { return fonts_[static_cast<std::size_t>(Face::Combo)]; }
  const Font& font(Face face) const { return fonts_[static_cast<std::size_t>(face)]; }

  // Where the assets live: the HARKER_ASSETS environment variable, then the
  // directory compiled into the program, then the one next to the
  // executable. An empty string means there are none.
  const std::string& dir() const { return dir_; }

  // The playfield's backdrop picture, or null when it is missing.
  SDL_Texture* background() const { return background_; }

 private:
  std::string dir_;
  SDL_Renderer* renderer_ = nullptr;
  Font fonts_[6];
  SDL_Texture* background_ = nullptr;
  // The Chinese glyphs, one texture for all three faces: they cut from the
  // same atlas, and it is by far the largest one.
  SDL_Texture* cjk_ = nullptr;
  // The same glyphs at twice the size, in one bit, for large text.
  SDL_Texture* cjk_big_ = nullptr;
  // The Chinese glyphs of the playfield's own faces: the 14-pixel atlas in a
  // copy that is scaled smoothly, for the heads-up display, and the atlas at
  // the size of the word of a judgement.
  SDL_Texture* hud_cjk_ = nullptr;
  SDL_Texture* judge_cjk_ = nullptr;
};

}  // namespace harker::app
