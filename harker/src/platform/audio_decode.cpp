#include "platform/audio_decode.hpp"

#include <SDL3/SDL.h>

#include <string>
#include <vector>

namespace harker::platform {

namespace {

// `close` says whether the stream is the reader's to close.
std::vector<float> decode(SDL_IOStream* io, bool close, int sample_rate, std::string* error) {
  if (io == nullptr) {
    if (error != nullptr) *error = SDL_GetError();
    return {};
  }
  SDL_AudioSpec source{};
  Uint8* data = nullptr;
  Uint32 length = 0;
  if (!SDL_LoadWAV_IO(io, close, &source, &data, &length)) {
    if (error != nullptr) *error = SDL_GetError();
    return {};
  }

  SDL_AudioSpec target{};
  target.format = SDL_AUDIO_F32LE;
  target.channels = 1;
  target.freq = sample_rate;

  std::vector<float> out;
  SDL_AudioStream* stream = SDL_CreateAudioStream(&source, &target);
  if (stream == nullptr) {
    if (error != nullptr) *error = SDL_GetError();
  } else {
    if (SDL_PutAudioStreamData(stream, data, static_cast<int>(length)) && SDL_FlushAudioStream(stream)) {
      const int available = SDL_GetAudioStreamAvailable(stream);
      if (available > 0) {
        out.resize(static_cast<std::size_t>(available) / sizeof(float));
        const int got = SDL_GetAudioStreamData(stream, out.data(), available);
        out.resize(got > 0 ? static_cast<std::size_t>(got) / sizeof(float) : 0);
      }
    } else if (error != nullptr) {
      *error = SDL_GetError();
    }
    SDL_DestroyAudioStream(stream);
  }
  SDL_free(data);
  return out;
}

}  // namespace

std::vector<float> decode_audio_file(const std::string& path, int sample_rate, std::string* error) {
  return decode(SDL_IOFromFile(path.c_str(), "rb"), true, sample_rate, error);
}

std::vector<float> decode_audio_memory(const std::uint8_t* data, std::size_t size, int sample_rate,
                                       std::string* error) {
  return decode(SDL_IOFromConstMem(data, static_cast<int>(size)), false, sample_rate, error);
}

}  // namespace harker::platform
