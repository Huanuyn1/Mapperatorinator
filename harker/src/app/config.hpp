#pragma once

#include <string>
#include <utility>
#include <vector>

#include "generator/generator.hpp"
#include "platform/keymap.hpp"

namespace harker::app {

// What the startup menu remembers between runs.
struct MenuSettings {
  std::string language = "english";  // "english" or "chinese"
  std::string background = "day";    // the wallpaper's name, or "none"
  int master_volume = 80;            // 0 to 100
  int music_volume = 100;
  int hit_sound_volume = 70;
  float scroll_speed = 1.0f;         // 0.5 to 3.0
  int offset_ms = 0;                 // -100 to 100
  bool fullscreen = false;
  bool show_fps = true;
  std::string notes = "normal";      // "normal" or "hidden"
  int quality = 1;                   // the picture behind the road: 0 none, 1 light, 2 full
  // Whether the game screen shows the numbers of the sound: the audio
  // backend, the error of the clock, the samples and the jumps. There is no
  // box for it in the menu; it is read from the file.
  bool debug = false;
  // Where the rack of floppy disks finds its files: `.osz` packages and
  // loose `.wav` files.
  std::string music_dir = "music";
};

// The player's configuration file.
//
// The format is line based and has four sections:
//
//   [keys]
//   d 0          <- the key "D" presses virtual lane 0
//   f 1
//
//   [columns]
//   0 0          <- source column 0 of the chart becomes virtual lane 0
//   2 1
//
//   [menu]
//   language english
//   background day
//
//   [generator]
//   backend auto
//   difficulty 5.5
//
// [keys] replaces the built-in binding entirely, so a file that wants a
// different layout lists every key it wants to keep. [columns] is only read
// for charts that do not have four columns. [menu] holds what the startup
// menu shows. [generator] holds how charts are generated (see
// docs/generator-api.md). A file without a section uses its defaults.
//
// A value is one word: it cannot contain spaces.
struct Config {
  platform::Keymap keymap;
  // Source column -> virtual lane.
  std::vector<std::pair<int, int>> columns;
  bool has_columns = false;
  MenuSettings menu;
  generator::Settings generator;

  // The built-in binding: D F J K.
  static Config defaults();
  // Reads a configuration file. A file that does not exist is not an error:
  // the defaults are returned. `error` is set when the file exists but cannot
  // be read. A file with a section or a setting it does not know is an error
  // and throws std::runtime_error.
  static Config load(const std::string& path, std::string* error);
  // Writes the configuration back, so that load() reads the same values
  // again. The file is written next to its destination and renamed over it,
  // so a crash never leaves a half-written file. Returns false and sets
  // `error` when the file cannot be written.
  static bool save(const Config& config, const std::string& path, std::string* error);
};

// Where the configuration is looked for when no other path is given.
inline constexpr const char* kConfigPath = "harker.conf";

}  // namespace harker::app
