#pragma once

#include "platform/audio_output.hpp"

// Each backend lives in its own translation unit and is compiled in only when
// the build found what it needs (the HARKER_AUDIO_* defines come from CMake).
// Adding a platform means adding a factory here and a source file next to the
// other ones for that OS; nothing else in the tree changes.

namespace harker::platform {

#if defined(HARKER_AUDIO_PIPEWIRE)
std::unique_ptr<AudioOutput> make_pipewire_output(const AudioConfig& config);
#endif

#if defined(HARKER_AUDIO_ALSA)
std::unique_ptr<AudioOutput> make_alsa_output(const AudioConfig& config);
#endif

// A fake device paced by the system clock, for tests and for machines with no
// sound hardware. Never chosen by "auto".
std::unique_ptr<AudioOutput> make_null_output(const AudioConfig& config);

}  // namespace harker::platform
