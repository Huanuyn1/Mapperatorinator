#include "platform/audio_output.hpp"

#include "platform/audio_backends.hpp"

namespace harker::platform {
namespace {

struct Backend {
  const char* name;
  std::unique_ptr<AudioOutput> (*make)(const AudioConfig&);
  bool auto_select;
};

const Backend kBackends[] = {
#if defined(HARKER_AUDIO_PIPEWIRE)
    {"pipewire", &make_pipewire_output, true},
#endif
#if defined(HARKER_AUDIO_ALSA)
    {"alsa", &make_alsa_output, true},
#endif
    {"null", &make_null_output, false},
};

}  // namespace

std::vector<std::string> available_audio_backends() {
  std::vector<std::string> names;
  for (const Backend& backend : kBackends) {
    if (backend.auto_select) names.emplace_back(backend.name);
  }
  return names;
}

std::unique_ptr<AudioOutput> make_audio_output(const AudioConfig& config,
                                               const std::string& backend, std::string* error) {
  if (config.render == nullptr) {
    if (error != nullptr) *error = "audio config has no render callback";
    return nullptr;
  }

  std::string tried;
  for (const Backend& b : kBackends) {
    const bool wanted = backend == "auto" ? b.auto_select : backend == b.name;
    if (!wanted) continue;

    std::unique_ptr<AudioOutput> output = b.make(config);
    if (output->start()) return output;

    if (!tried.empty()) tried += "; ";
    tried += std::string(b.name) + ": " + output->last_error();
    if (backend != "auto") break;
  }

  if (error != nullptr) {
    if (tried.empty()) {
      std::string known;
      for (const Backend& b : kBackends) {
        if (!known.empty()) known += ", ";
        known += b.name;
      }
      *error = "no audio backend '" + backend + "' in this build (have: " + known + ")";
    } else {
      *error = tried;
    }
  }
  return nullptr;
}

}  // namespace harker::platform
