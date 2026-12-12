#include "platform/audio_convert.hpp"

#include <string>
#include <vector>

#include "platform/process.hpp"

namespace harker::platform {
namespace {

// The program that does the work. It is the one that is on most machines and
// that knows every format a beatmap's audio comes in.
constexpr const char* kConverter = "ffmpeg";

}  // namespace

bool convert_audio_to_wav(const std::string& source, const std::string& target, int sample_rate,
                          std::string* error) {
  const auto fail = [error](const std::string& why) {
    if (error != nullptr) *error = why;
    return false;
  };
  // ffmpeg writes to the file it is told to; -y answers the question it asks.
  const std::vector<std::string> argv = {
      kConverter,
      "-nostdin",
      "-loglevel",
      "error",
      "-y",
      "-i",
      source,
      "-ac",
      "1",
      "-ar",
      std::to_string(sample_rate),
      "-c:a",
      "pcm_s16le",
      target,
  };
  Process process;
  if (!process.start(argv, {}, error)) {
    return fail("cannot run " + std::string(kConverter) + " to convert the audio (" +
                (error != nullptr ? *error : std::string{}) +
                "); install ffmpeg, or use a package whose audio is a WAV");
  }
  std::string output;
  while (process.read(&output, 50)) {
  }
  const int status = process.wait();
  if (status != 0) {
    return fail("the audio could not be converted (" + output + ")");
  }
  return true;
}

}  // namespace harker::platform
