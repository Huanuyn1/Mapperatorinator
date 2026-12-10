// chart_gen: makes a chart for an audio file, or checks one, without a window
// and without SDL. It is what a model is run against in bulk, and what the
// game side uses to try the generator path end to end.
//
//   chart_gen --audio song.wav --out song.osu [--difficulty 5.5] [--keymap harker.conf]
//   chart_gen --check song.osu --audio song.wav
//
// The generator comes from the [generator] section of the configuration file.
// The key bindings in that file are read but not checked: telling whether a
// key name exists is the platform's job, and that is the game's.

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>

#include "app/chart_source.hpp"
#include "app/config.hpp"
#include "core/chart.hpp"

namespace {

void usage(const char* argv0) {
  std::printf(
      "usage:\n"
      "  %s --audio FILE --out FILE.osu [--difficulty N] [--generator NAME] [--keymap FILE]\n"
      "      generate a chart for FILE and write it to FILE.osu\n"
      "  %s --check FILE.osu --audio FILE\n"
      "      check a chart the way the game checks a generated one\n"
      "\n"
      "  --audio FILE       the audio the chart is for\n"
      "  --out FILE         where to write the generated chart\n"
      "  --check FILE       the chart to check\n"
      "  --difficulty N     star rating to aim for, 0 to 10 (default: the configuration file)\n"
      "  --generator NAME   the chart generator: auto, off or a backend's name\n"
      "                     (default: the configuration file). The reference backend is\n"
      "                     \"canned\": it returns the .osu that [generator] model names.\n"
      "  --keymap FILE      configuration file (default: %s)\n",
      argv0, argv0, harker::app::kConfigPath);
}

}  // namespace

int main(int argc, char** argv) {
  std::string audio;
  std::string out;
  std::string check;
  std::string keymap = harker::app::kConfigPath;
  std::string generator;
  bool difficulty_given = false;
  double difficulty = 0.0;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    const auto value = [&](std::string& target) {
      if (i + 1 >= argc) {
        std::fprintf(stderr, "missing value for %s\n\n", arg.c_str());
        usage(argv[0]);
        std::exit(2);
      }
      target = argv[++i];
    };
    if (arg == "--audio") {
      value(audio);
    } else if (arg == "--out") {
      value(out);
    } else if (arg == "--check") {
      value(check);
    } else if (arg == "--keymap") {
      value(keymap);
    } else if (arg == "--generator") {
      value(generator);
    } else if (arg == "--difficulty") {
      std::string raw;
      value(raw);
      char* end = nullptr;
      difficulty = std::strtod(raw.c_str(), &end);
      // Written so that a "nan" is out of range too: it compares false with everything.
      if (end == raw.c_str() || *end != '\0' || !(difficulty >= 0.0 && difficulty <= 10.0)) {
        std::fprintf(stderr, "--difficulty must be a number from 0 to 10\n");
        return 2;
      }
      difficulty_given = true;
    } else if (arg == "--help" || arg == "-h") {
      usage(argv[0]);
      return 0;
    } else {
      std::fprintf(stderr, "unknown option %s\n\n", arg.c_str());
      usage(argv[0]);
      return 2;
    }
  }

  // Exactly one of --out and --check says what to do; both need --audio.
  const bool checking = !check.empty();
  if (audio.empty() || (checking && !out.empty()) || (!checking && out.empty())) {
    std::fprintf(stderr, "give --audio and exactly one of --out and --check\n\n");
    usage(argv[0]);
    return 2;
  }

  try {
    std::string error;
    if (checking) {
      const harker::Chart chart = harker::load_osu(check);
      const std::string name = std::filesystem::path(audio).filename().string();
      const harker::SongTime duration = harker::app::wav_duration(audio);
      if (!harker::app::check_generated(chart, name, duration, &error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
      }
      harker::app::print_chart_summary(chart);
      if (duration == 0) {
        std::printf("note: %s is not a WAV file, so the length of the audio was not checked\n",
                    audio.c_str());
      }
      return 0;
    }

    harker::app::Config config = harker::app::Config::load(keymap, &error);
    if (!error.empty()) {
      std::fprintf(stderr, "%s\n", error.c_str());
      return 1;
    }
    // The command line wins over the file for this run.
    if (difficulty_given) config.generator.difficulty = difficulty;
    if (!generator.empty()) config.generator.backend = generator;
    if (!harker::app::generate_chart_file(config, audio, out, &error)) {
      std::fprintf(stderr, "%s\n", error.c_str());
      return 1;
    }
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
}
