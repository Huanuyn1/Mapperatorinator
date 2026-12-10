#include "app/chart_source.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <system_error>
#include <utility>

#include "generator/generator.hpp"

namespace harker::app {
namespace {

// Two notes on one lane closer than this cannot both be hit: the key has to
// come up and go down again inside the gap. It is the width of the Perfect
// window.
constexpr SongTime kMinLaneGap = millis(25);

// A note may end this much after the audio does. Times are whole
// milliseconds, and a chart that stops with the music is not a broken one.
constexpr SongTime kAudioEndSlack = millis(100);

std::string absolute_path(const std::string& path) {
  std::error_code ec;
  const std::filesystem::path absolute = std::filesystem::absolute(path, ec);
  if (ec) return path;
  return absolute.lexically_normal().string();
}

std::string file_name(const std::string& path) {
  return std::filesystem::path(path).filename().string();
}

// A time in seconds with one decimal, for a message.
std::string seconds_text(SongTime time) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.1f", static_cast<double>(time) / kMicrosPerSecond);
  return text;
}

// A time in whole milliseconds, for a message.
std::string millis_text(SongTime time) {
  return std::to_string(time / kMicrosPerMilli);
}

// Which columns of the chart to use. A chart that does not have four columns
// is thinned out evenly, unless the configuration names the columns to take.
std::vector<int> column_selection(const Chart& chart, const Config& config) {
  if (chart.lanes == kGameLanes || !config.has_columns) {
    return default_column_selection(chart.lanes);
  }
  std::vector<int> selection(static_cast<std::size_t>(kGameLanes), -1);
  for (const auto& column : config.columns) {
    selection[static_cast<std::size_t>(column.second)] = column.first;
  }
  return selection;
}

// The chart's audio file resolved against the chart's directory, or an empty
// string when the chart names none or the file does not exist.
std::string resolve_audio_path(const Chart& chart, const std::string& chart_path) {
  if (chart.audio_file.empty()) return {};
  const std::filesystem::path audio(chart.audio_file);
  if (audio.is_absolute()) return std::filesystem::exists(audio) ? audio.string() : std::string{};
  const std::filesystem::path resolved = std::filesystem::path(chart_path).parent_path() / audio;
  return std::filesystem::exists(resolved) ? resolved.string() : std::string{};
}

// Asks the configured generator for a chart of `audio_path`.
bool generate(const Config& config, const std::string& audio_path, const generator::Watch& watch,
              generator::Result* result, std::string* error) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(audio_path, ec)) {
    if (error != nullptr) *error = "audio file not found: " + audio_path;
    return false;
  }

  const std::unique_ptr<generator::ChartGenerator> chart_generator =
      generator::make_generator(config.generator, error);
  if (chart_generator == nullptr) return false;

  generator::Request request;
  request.audio_path = absolute_path(audio_path);
  request.lanes = kGameLanes;
  request.difficulty = config.generator.difficulty;
  request.seed = config.generator.seed;

  if (!chart_generator->generate(request, watch, result)) {
    if (error != nullptr) {
      *error = result->error.empty() ? std::string("the chart generator failed") : result->error;
    }
    return false;
  }
  return true;
}

}  // namespace

bool check_audio_span(const Chart& chart, SongTime audio_duration, std::string* error) {
  if (audio_duration <= 0) return true;
  if (chart.last_time() <= audio_duration + kAudioEndSlack) return true;
  if (error != nullptr) {
    *error = "the generated chart was rejected: its last note ends at " +
             seconds_text(chart.last_time()) + " s but the audio is only " +
             seconds_text(audio_duration) + " s long";
  }
  return false;
}

bool check_generated(const Chart& chart, const std::string& audio_file_name,
                     SongTime audio_duration, std::string* error) {
  const auto reject = [error](const std::string& why) {
    if (error != nullptr) *error = "the generated chart was rejected: " + why;
    return false;
  };

  if (chart.audio_file != audio_file_name) {
    return reject("AudioFilename is \"" + chart.audio_file + "\", it must be \"" +
                  audio_file_name + "\"");
  }
  if (chart.lanes != kGameLanes) {
    return reject("it has " + std::to_string(chart.lanes) +
                  " columns; a generated chart must have four");
  }
  if (chart.notes.empty()) return reject("it has no notes");

  // The notes are sorted by time, so each lane's notes arrive in order.
  std::array<bool, kGameLanes> seen = {};
  std::array<SongTime, kGameLanes> lane_end = {};
  for (const Note& note : chart.notes) {
    if (note.time < 0 || note.end_time < note.time) {
      return reject("a note has a negative time");
    }
    if (note.lane < 0 || note.lane >= kGameLanes) {
      return reject("a note is on column " + std::to_string(note.lane) + ", outside the four lanes");
    }
    const auto lane = static_cast<std::size_t>(note.lane);
    if (seen[lane] && note.time - lane_end[lane] < kMinLaneGap) {
      return reject("two notes on lane " + std::to_string(note.lane) + " are " +
                    millis_text(note.time - lane_end[lane]) + " ms apart, closer than the " +
                    millis_text(kMinLaneGap) + " ms a key needs to be pressed again");
    }
    seen[lane] = true;
    lane_end[lane] = note.end_time;
  }

  return check_audio_span(chart, audio_duration, error);
}

SongTime wav_duration(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return 0;

  char riff[12];
  in.read(riff, sizeof(riff));
  if (!in || std::memcmp(riff, "RIFF", 4) != 0 || std::memcmp(riff + 8, "WAVE", 4) != 0) return 0;

  // WAV is little endian whatever the machine is.
  const auto le32 = [](const unsigned char* bytes) {
    return static_cast<std::uint32_t>(bytes[0]) | static_cast<std::uint32_t>(bytes[1]) << 8 |
           static_cast<std::uint32_t>(bytes[2]) << 16 | static_cast<std::uint32_t>(bytes[3]) << 24;
  };

  std::uint32_t byte_rate = 0;
  while (in) {
    unsigned char header[8];
    in.read(reinterpret_cast<char*>(header), sizeof(header));
    if (!in) return 0;
    const std::uint32_t size = le32(header + 4);

    if (std::memcmp(header, "fmt ", 4) == 0) {
      unsigned char format[16];
      if (size < sizeof(format)) return 0;
      in.read(reinterpret_cast<char*>(format), sizeof(format));
      if (!in) return 0;
      byte_rate = le32(format + 8);
      in.seekg(static_cast<std::streamoff>(size - sizeof(format)), std::ios::cur);
    } else if (std::memcmp(header, "data", 4) == 0) {
      if (byte_rate == 0) return 0;
      return static_cast<SongTime>(static_cast<std::uint64_t>(size) * kMicrosPerSecond / byte_rate);
    } else {
      // Chunks are padded to an even size.
      in.seekg(static_cast<std::streamoff>(size + (size & 1u)), std::ios::cur);
    }
  }
  return 0;
}

bool load_chart_source(const Config& config, const std::string& chart_path,
                       const std::string& audio_path, ChartSource* out, std::string* error) {
  try {
    Chart loaded;
    if (!chart_path.empty()) {
      loaded = load_osu(chart_path);
      out->origin = ChartSource::Origin::File;
      const std::string named = resolve_audio_path(loaded, chart_path);
      out->audio_path = named.empty() ? std::string{} : absolute_path(named);
      if (!audio_path.empty()) out->audio_path = absolute_path(audio_path);
    } else if (!audio_path.empty()) {
      generator::Result result;
      if (!generate(config, audio_path, generator::Watch{}, &result, error)) return false;
      if (result.osu.empty()) {
        if (error != nullptr) *error = "the chart generator returned no beatmap";
        return false;
      }
      std::istringstream in(result.osu);
      loaded = parse_osu(in);
      out->origin = ChartSource::Origin::Generator;
      out->audio_path = result.audio_path.empty() ? absolute_path(audio_path)
                                                  : absolute_path(result.audio_path);
      // How long the audio is gets checked once it has been decoded: that is
      // the length the game will really play.
      if (!check_generated(loaded, file_name(out->audio_path), 0, error)) return false;
    } else {
      loaded = make_demo_chart();
      out->origin = ChartSource::Origin::Demo;
      out->audio_path.clear();
    }

    map_chart_source(config, loaded, out);
    return true;
  } catch (const std::exception& e) {
    if (error != nullptr) *error = e.what();
    return false;
  }
}

void map_chart_source(const Config& config, const Chart& chart, ChartSource* out) {
  out->source_columns = chart.lanes;
  out->selection = column_selection(chart, config);
  out->chart = select_columns(chart, out->selection, &out->dropped);
}

bool generate_chart(const Config& config, const std::string& audio_path,
                    const generator::Watch& watch, generator::Result* result, std::string* error) {
  return generate(config, audio_path, watch, result, error);
}

bool generate_chart_file(const Config& config, const std::string& audio_path,
                         const std::string& output_path, std::string* error) {
  try {
    generator::Result result;
    if (!generate(config, audio_path, generator::Watch{}, &result, error)) return false;
    if (result.osu.empty()) {
      if (error != nullptr) *error = "the chart generator returned no beatmap";
      return false;
    }
    std::istringstream in(result.osu);
    const Chart chart = parse_osu(in);

    const std::string playable =
        result.audio_path.empty() ? absolute_path(audio_path) : absolute_path(result.audio_path);
    const SongTime duration = wav_duration(playable);
    if (!check_generated(chart, file_name(playable), duration, error)) return false;
    if (duration == 0) {
      std::printf("note: %s is not a WAV file, so the length of the audio was not checked\n",
                  playable.c_str());
    }

    // The text is written as the generator returned it: a check that passed
    // does not get to rewrite anything.
    std::ofstream out(output_path, std::ios::binary | std::ios::trunc);
    if (!out) {
      if (error != nullptr) *error = "cannot write " + output_path;
      return false;
    }
    out << result.osu;
    out.flush();
    if (!out) {
      if (error != nullptr) *error = "cannot write " + output_path;
      return false;
    }

    std::printf("wrote %s for %s\n", output_path.c_str(), playable.c_str());
    print_chart_summary(chart);
    return true;
  } catch (const std::exception& e) {
    if (error != nullptr) *error = e.what();
    return false;
  }
}

void print_chart_summary(const Chart& chart) {
  std::printf("chart: %s  (%zu notes, %zu holds, %d lanes)\n",
              chart.title.empty() ? "(untitled)" : chart.title.c_str(), chart.notes.size(),
              chart.hold_count(), chart.lanes);
}

}  // namespace harker::app
