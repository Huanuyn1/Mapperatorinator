#include "app/package_source.hpp"

#include <sstream>

#include "app/library.hpp"
#include "platform/audio_decode.hpp"

namespace harker::app {
namespace {

// The rate the game mixes at; see kSampleRate in app.cpp.
constexpr int kPackageSampleRate = 48000;

}  // namespace

bool load_package(const Config& config, const std::string& osz_path, ChartSource* out,
                  std::vector<float>* music, std::string* error) {
  try {
    Package package;
    if (!read_package(osz_path, &package, error)) return false;
    // The game decodes WAV and nothing else. A package whose audio is an
    // mp3 has to be prepared (converted) before it can be played.
    if (package.audio_name.size() < 4 ||
        package.audio_name.compare(package.audio_name.size() - 4, 4, ".wav") != 0) {
      if (error != nullptr) {
        *error = "the audio in the package is " + package.audio_name +
                 ", and the game can only play WAV; import it again and it will be converted";
      }
      return false;
    }
    std::istringstream in(package.osu_text);
    const Chart loaded = parse_osu(in);
    if (!check_generated(loaded, package.audio_name, 0, error)) return false;

    *music = platform::decode_audio_memory(package.audio.data(), package.audio.size(),
                                           kPackageSampleRate, error);
    if (music->empty()) return false;
    // The chart was made for this audio: no note may end after it does.
    const SongTime duration =
        static_cast<SongTime>(music->size()) * kMicrosPerSecond / kPackageSampleRate;
    if (!check_audio_span(loaded, duration, error)) return false;

    out->origin = ChartSource::Origin::File;
    out->audio_path = osz_path;
    map_chart_source(config, loaded, out);
    return true;
  } catch (const std::exception& e) {
    if (error != nullptr) *error = e.what();
    return false;
  }
}

}  // namespace harker::app
