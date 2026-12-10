#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// The chart generator: an audio file goes in, an osu!mania beatmap comes out.
//
// This is the seam between the game and whatever makes its charts. The game
// side only ever sees this header: a Request with the path of an audio file,
// and a Result with the text of a beatmap. How the beatmap is made (a process
// on this machine, a service somewhere else, a model linked into the program)
// is the backend's business and is not visible here.
//
// Nothing in this layer knows about the judge, the picture or SDL: the beatmap
// text is checked and parsed by the app, which owns those.
//
// The contract is described in docs/generator-api.md.

namespace harker::generator {

// What the game asks for.
struct Request {
  // A real file path on this machine. The generator reads the file itself;
  // the game does not hand over decoded samples.
  std::string audio_path;
  // The game always plays four columns.
  int lanes = 4;
  // The difficulty to aim for, as a star rating. 0 leaves it to the model.
  double difficulty = 0.0;
  // 0 lets the model pick. A model may ignore it; the same seed does not
  // promise the same chart on another machine.
  std::uint64_t seed = 0;
};

// How a call is watched. Both parts are optional.
struct Watch {
  // Called on the generating thread. `fraction` is between 0.0 and 1.0; a
  // backend that only knows stages passes 0.0 and puts the stage in `stage`.
  std::function<void(double fraction, const std::string& stage)> progress;
  // Set to true to ask the call to give up; generate() then returns false.
  const std::atomic<bool>* cancel = nullptr;
};

struct Result {
  // The text of an osu!mania beatmap with four columns.
  std::string osu;
  // The audio the game should play, when that is not the file in the request
  // (a backend may hand over a converted copy). Empty means the request's.
  std::string audio_path;
  // An osu! package (`.osz`) the backend wrote, with the chart and the audio
  // in it. When this is set the game takes the chart from the package, and
  // `osu` may be empty.
  std::string osz_path;
  // Why there is no usable `osu`.
  std::string error;
};

class ChartGenerator {
 public:
  virtual ~ChartGenerator() = default;

  virtual const char* name() const = 0;

  // Changes whenever the same request would get a different answer: the model
  // and its weights, and the settings that shape its output. It is part of the
  // cache key, so a chart made by an older model is not taken for a new one.
  virtual std::string fingerprint() const = 0;

  // Blocks until there is an answer. Runs on the caller's thread, which is
  // never the audio thread. Returns false and fills `result->error` on failure.
  virtual bool generate(const Request& request, const Watch& watch, Result* result) = 0;
};

// What [generator] in the configuration file says. Filled in by the app.
struct Settings {
  // "auto" tries what this build has, "off" switches generation off, anything
  // else names a backend.
  std::string backend = "auto";
  double difficulty = 0.0;
  std::uint64_t seed = 0;
  // How long a call may take before the backend gives up. 0 means no limit.
  int timeout_s = 600;
  // What a backend makes of the six below is its own business. For
  // Mapperatorinator: `command` is the program to run (`python` when
  // empty), `script` its inference.py, `model` the trained model, `lora` the
  // LoRA weights on top of it.
  std::string model;
  std::string endpoint;
  std::string command;
  std::string cache_dir;
  std::string script = "inference.py";
  std::string lora;
};

// The generators "auto" can choose, in the order it tries them.
std::vector<std::string> available_generators();

// Returns nullptr and sets `error` when the backend asked for cannot be made.
std::unique_ptr<ChartGenerator> make_generator(const Settings& settings, std::string* error);

}  // namespace harker::generator
