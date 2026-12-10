#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace harker::platform {

// Decodes an audio file into mono float PCM at `sample_rate`.
//
// SDL3 decodes WAV files and nothing else; other formats need a decoder
// library, which the framework does not pull in yet.
//
// Returns an empty vector and sets `error` on failure.
std::vector<float> decode_audio_file(const std::string& path, int sample_rate, std::string* error);

// The same for a WAV file that is already in memory, as it is inside an
// osu! package.
std::vector<float> decode_audio_memory(const std::uint8_t* data, std::size_t size, int sample_rate,
                                       std::string* error);

}  // namespace harker::platform
