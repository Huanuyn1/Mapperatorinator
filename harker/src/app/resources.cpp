#include "app/resources.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

namespace harker::app {
namespace {

// Where the assets are: the environment first, then the directory compiled in,
// then next to the executable.
std::string find_asset_dir() {
  namespace fs = std::filesystem;
  if (const char* env = std::getenv("HARKER_ASSETS"); env != nullptr && *env != '\0') return env;
#ifdef HARKER_ASSET_DIR
  if (fs::is_directory(HARKER_ASSET_DIR)) return HARKER_ASSET_DIR;
#endif
  if (const char* base = SDL_GetBasePath(); base != nullptr) {
    const fs::path candidate = fs::path(base) / "assets" / "y2k";
    if (fs::is_directory(candidate)) return candidate.string();
  }
  return {};
}

}  // namespace

Resources::~Resources() {
  if (cjk_ != nullptr) SDL_DestroyTexture(cjk_);
  if (cjk_big_ != nullptr) SDL_DestroyTexture(cjk_big_);
  if (hud_cjk_ != nullptr) SDL_DestroyTexture(hud_cjk_);
  if (judge_cjk_ != nullptr) SDL_DestroyTexture(judge_cjk_);
  if (background_ != nullptr) SDL_DestroyTexture(background_);
}

void Resources::init(SDL_Renderer* renderer) {
  renderer_ = renderer;
  dir_ = find_asset_dir();
  if (dir_.empty()) {
    std::fprintf(stderr, "resources: no assets found (set HARKER_ASSETS); using the built-in font\n");
    return;
  }
  const std::string fonts = dir_ + "/fonts/";
  const std::string cjk_path = fonts + "cjk/atlas-cjk-14.png";
  // The Chinese glyphs are decoded once and made into two textures: the one
  // every face shares, and a copy for the playfield that is scaled smoothly.
  SDL_Surface* cjk_surface = nullptr;
  if (kAtlasCjk.cell_w > 0) {
    cjk_surface = SDL_LoadPNG(cjk_path.c_str());
    cjk_ = Font::load_atlas(renderer_, cjk_surface, false);
    // Without the atlas the Chinese characters are simply not there, and
    // nothing else says so.
    if (cjk_ == nullptr) {
      std::fprintf(stderr, "font: the CJK atlas %s is missing; Chinese text will not show\n",
                   cjk_path.c_str());
    }
  }
  const std::string cjk_big_path = fonts + "cjk/atlas-cjk-28.png";
  if (kAtlasCjkBig.cell_w > 0) cjk_big_ = Font::load_atlas(renderer_, cjk_big_path);
  bool ok = true;
  ok &= fonts_[static_cast<std::size_t>(Face::Mono)].load(
      renderer_, fonts + "departure-mono/atlas-mono-11.png", kAtlasMono, cjk_, &kAtlasCjk, cjk_big_,
      &kAtlasCjkBig);
  ok &= fonts_[static_cast<std::size_t>(Face::Bold)].load(
      renderer_, fonts + "ms-sans-serif/atlas-bold-11.png", kAtlasBold, cjk_, &kAtlasCjk, cjk_big_,
      &kAtlasCjkBig);
  ok &= fonts_[static_cast<std::size_t>(Face::Regular)].load(
      renderer_, fonts + "ms-sans-serif/atlas-regular-11.png", kAtlasRegular, cjk_, &kAtlasCjk, cjk_big_,
      &kAtlasCjkBig);
  if (!ok) {
    std::fprintf(stderr, "resources: a font atlas is missing under %s; using the built-in font\n",
                 fonts.c_str());
  }

  // The playfield's faces are smoothed. The heads-up display takes its
  // Chinese glyphs from the 14-pixel atlas the menu uses, in a second copy
  // that is scaled smoothly and drawn 22/14 times as large, so that they
  // match its Latin glyphs. An atlas of its own at that size, with all of
  // GB2312 in it, cost half a second to load.
  const std::string game = fonts + "noto-sans-cjk/";
  if (cjk_surface != nullptr && kAtlasHud.cell_w > 0) {
    hud_cjk_ = Font::load_atlas(renderer_, cjk_surface, true);
  }
  if (cjk_surface != nullptr) SDL_DestroySurface(cjk_surface);
  if (kAtlasJudgeCjk.cell_w > 0) {
    judge_cjk_ = Font::load_atlas(renderer_, game + "atlas-judge-cjk-48.png", true);
  }
  const float hud_cjk_scale = kAtlasCjk.cell_w > 0
                                  ? static_cast<float>(kAtlasHudPixels) / static_cast<float>(kAtlasCjk.cell_w)
                                  : 1.0f;
  bool game_ok = true;
  if (kAtlasHud.cell_w > 0) {
    game_ok &= fonts_[static_cast<std::size_t>(Face::Hud)].load(
        renderer_, game + "atlas-hud-22.png", kAtlasHud, hud_cjk_, &kAtlasCjk, nullptr, nullptr,
        true, hud_cjk_scale);
  }
  if (kAtlasJudge.cell_w > 0) {
    game_ok &= fonts_[static_cast<std::size_t>(Face::Judge)].load(
        renderer_, game + "atlas-judge-48.png", kAtlasJudge, judge_cjk_, &kAtlasJudgeCjk, nullptr,
        nullptr, true);
  }
  if (kAtlasCombo.cell_w > 0) {
    game_ok &= fonts_[static_cast<std::size_t>(Face::Combo)].load(
        renderer_, game + "atlas-combo-96.png", kAtlasCombo, nullptr, nullptr, nullptr, nullptr,
        true);
  }
  if (!game_ok) {
    std::fprintf(stderr,
                 "resources: a playfield font atlas is missing under %s; using the built-in font\n",
                 game.c_str());
  }

  // The playfield's backdrop picture. Missing is not an error: the gradient
  // the screen is cleared to still shows.
  const std::string bg_path = dir_ + "/skin/background.png";
  SDL_Surface* bg = SDL_LoadPNG(bg_path.c_str());
  if (bg != nullptr) {
    background_ = SDL_CreateTextureFromSurface(renderer_, bg);
    SDL_DestroySurface(bg);
    if (background_ != nullptr) SDL_SetTextureScaleMode(background_, SDL_SCALEMODE_LINEAR);
  }
}

}  // namespace harker::app
