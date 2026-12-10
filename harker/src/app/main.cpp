// harker: a four-key rhythm game framework.
//
// The game loop is deliberately thin: input events are judged by the song time
// they happened at (derived from the audio output's clock), and the picture is
// drawn from the current song time. Nothing in src/core knows about SDL or the
// OS; everything in src/platform does.
//
// This file is the entry point: it reads the command line and hands over to
// App, which holds the window, the menu, the game and the loop that runs them.

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>

#include "app/app.hpp"
#include "app/chart_source.hpp"
#include "platform/audio_output.hpp"

namespace {

using harker::app::App;

void usage(const char* argv0) {
  std::printf(
      "usage: %s [options]\n"
      "  --chart FILE        osu!mania beatmap (default: built-in demo chart)\n"
      "  --audio FILE        play this audio; with no --chart, a chart is generated for it\n"
      "  --difficulty N      star rating a generated chart should aim for (0 to 10)\n"
      "  --generator NAME    chart generator: auto, off or a backend's name\n"
      "  --generate-only FILE  generate a chart for --audio, write it to FILE and exit\n"
      "  --backend NAME      audio backend: auto, %s, null\n"
      "  --audio-target NAME device or PipeWire node to play through\n"
      "  --autoplay          a bot presses every note exactly on time\n"
      "  --replay FILE       replay an input file recorded with --record\n"
      "  --record FILE       save this run's inputs to a file\n"
      "  --keymap FILE       key bindings and column mapping (default: %s)\n"
      "  --headless          run without a window (with --autoplay or --replay)\n"
      "  --skip-menu         start the game right away, without the startup menu\n"
      "  --debug             show developer information on the game screen\n"
      "  --seconds N         stop after N seconds\n"
      "  --offset-ms X       extra output latency in milliseconds (calibration)\n",
      argv0, [] {
        std::string names;
        for (const std::string& name : harker::platform::available_audio_backends()) {
          if (!names.empty()) names += ", ";
          names += name;
        }
        return names;
      }().c_str(), App::Options{}.config_path.c_str());
}

bool parse(int argc, char** argv, App::Options& opt, std::string& error) {
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    auto value = [&](std::string& out) {
      if (i + 1 >= argc) {
        error = "missing value for " + arg;
        return false;
      }
      out = argv[++i];
      return true;
    };
    std::string raw;
    if (arg == "--chart") {
      if (!value(opt.chart_path)) return false;
    } else if (arg == "--audio") {
      if (!value(opt.audio_path)) return false;
    } else if (arg == "--generate-only") {
      if (!value(opt.generate_path)) return false;
      opt.generate_only = true;
    } else if (arg == "--difficulty") {
      if (!value(raw)) return false;
      char* end = nullptr;
      const double rating = std::strtod(raw.c_str(), &end);
      // Written so that a "nan" is out of range too: it compares false with everything.
      if (end == raw.c_str() || *end != '\0' || !(rating >= 0.0 && rating <= 10.0)) {
        error = "--difficulty must be a number from 0 to 10";
        return false;
      }
      opt.difficulty = rating;
      opt.difficulty_given = true;
    } else if (arg == "--generator") {
      if (!value(opt.generator)) return false;
    } else if (arg == "--backend") {
      if (!value(opt.backend)) return false;
    } else if (arg == "--audio-target") {
      if (!value(opt.target)) return false;
    } else if (arg == "--autoplay") {
      opt.autoplay = true;
    } else if (arg == "--replay") {
      if (!value(opt.replay_path)) return false;
    } else if (arg == "--record") {
      if (!value(opt.record_path)) return false;
    } else if (arg == "--keymap") {
      if (!value(opt.config_path)) return false;
    } else if (arg == "--headless") {
      opt.headless = true;
    } else if (arg == "--skip-menu") {
      opt.skip_menu = true;
    } else if (arg == "--debug") {
      opt.debug = true;
    } else if (arg == "--help" || arg == "-h") {
      return false;  // no error: main prints the usage
    } else if (arg == "--seconds") {
      if (!value(raw)) return false;
      opt.seconds = std::atoi(raw.c_str());
    } else if (arg == "--offset-ms") {
      if (!value(raw)) return false;
      opt.offset_ms = std::atof(raw.c_str());
      opt.offset_given = true;
    } else {
      error = "unknown option " + arg;
      return false;
    }
  }
  if (opt.generate_only) {
    // Generating a chart needs no window and no input.
    if (opt.audio_path.empty()) {
      error = "--generate-only needs --audio: it makes a chart for an audio file";
      return false;
    }
    return true;
  }
  if (opt.headless && !opt.autoplay && opt.replay_path.empty()) {
    error = "--headless needs --autoplay or --replay: there is no input without a window";
    return false;
  }
  return true;
}

// --generate-only: make a chart for an audio file, write it out, and stop.
int generate_only(const App::Options& opt) {
  try {
    std::string read_error;
    harker::app::Config config = harker::app::Config::load(opt.config_path, &read_error);
    if (!read_error.empty()) {
      std::fprintf(stderr, "%s\n", read_error.c_str());
      return 1;
    }
    // The command line wins over the file for this run.
    if (opt.difficulty_given) config.generator.difficulty = opt.difficulty;
    if (!opt.generator.empty()) config.generator.backend = opt.generator;
    std::string error;
    if (!harker::app::generate_chart_file(config, opt.audio_path, opt.generate_path, &error)) {
      std::fprintf(stderr, "%s\n", error.c_str());
      return 1;
    }
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
}

}  // namespace

int main(int argc, char** argv) {
  App::Options opt;
  std::string error;
  if (!parse(argc, argv, opt, error)) {
    if (!error.empty()) std::fprintf(stderr, "%s\n\n", error.c_str());
    usage(argv[0]);
    return error.empty() ? 0 : 2;
  }
  if (opt.generate_only) return generate_only(opt);
  try {
    App app;
    if (!app.init(opt, &error)) {
      std::fprintf(stderr, "%s\n", error.c_str());
      return 1;
    }
    return app.run();
  } catch (const std::exception& e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
}
