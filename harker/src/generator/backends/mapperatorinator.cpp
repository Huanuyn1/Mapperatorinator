#include "generator/backends/mapperatorinator.hpp"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <system_error>
#include <utility>

#include "platform/process.hpp"

namespace harker::generator {
namespace {

namespace fs = std::filesystem;

// One setting for Hydra, the way it takes a value with spaces in it.
std::string override(const char* key, const std::string& value) {
  return std::string(key) + "='" + value + "'";
}

// The last percentage in a piece of what the model printed, and the word
// before the colon that goes with it: "Refine:  45%|####  | 9/20" is 0.45 and
// "Refine". The bar is drawn again and again on one line, so a piece of
// output holds several updates and the last one is the one that counts.
bool parse_progress(const std::string& text, double* fraction, std::string* stage) {
  for (std::size_t at = text.rfind('%'); at != std::string::npos;
       at = at == 0 ? std::string::npos : text.rfind('%', at - 1)) {
    std::size_t begin = at;
    while (begin > 0 && text[begin - 1] >= '0' && text[begin - 1] <= '9' && at - begin < 3) --begin;
    if (begin == at) continue;  // a '%' that is not a percentage
    if (begin > 0 && text[begin - 1] >= '0' && text[begin - 1] <= '9') continue;  // too many digits
    *fraction = std::stod(text.substr(begin, at - begin)) / 100.0;

    const std::size_t line = text.find_last_of("\r\n", at);
    const std::size_t from = line == std::string::npos ? 0 : line + 1;
    const std::size_t colon = text.find(':', from);
    stage->clear();
    if (colon != std::string::npos && colon < at && at - colon < 60) {
      std::size_t first = from;
      while (first < colon && text[first] == ' ') ++first;
      *stage = text.substr(first, colon - first);
    }
    return true;
  }
  return false;
}

class MapperatorinatorGenerator final : public ChartGenerator {
 public:
  explicit MapperatorinatorGenerator(Settings settings) : settings_(std::move(settings)) {}

  const char* name() const override { return "mapperatorinator"; }

  // What would make the same request get a different answer: which model,
  // which weights on top of it, which script.
  std::string fingerprint() const override {
    return "mapperatorinator:" + settings_.model + ":" + settings_.lora + ":" + settings_.script;
  }

  bool generate(const Request& request, const Watch& watch, Result* result) override {
    const auto fail = [&](std::string why, const fs::path& directory) {
      result->error = std::move(why);
      std::error_code ignored;
      if (!directory.empty()) fs::remove_all(directory, ignored);
      return false;
    };
    if (request.audio_path.empty()) return fail("there is no audio file to make a chart for", {});

    // A directory of its own for the result: the model names its file with a
    // uuid, so the name is only known once it is there.
    std::random_device random;
    const fs::path directory = fs::temp_directory_path() /
                               ("harker-map-" + std::to_string(random()) + std::to_string(random()));
    std::error_code made;
    fs::create_directories(directory, made);
    if (made) return fail("cannot make " + directory.string(), {});

    std::vector<std::string> argv = {settings_.command, settings_.script};
    argv.push_back(override("audio_path", request.audio_path));
    argv.push_back(override("output_path", directory.string()));
    argv.push_back(override("model_path", settings_.model));
    if (!settings_.lora.empty()) argv.push_back(override("lora_path", settings_.lora));
    argv.push_back("gamemode=3");  // osu!mania
    argv.push_back("keycount=" + std::to_string(request.lanes));
    if (request.difficulty > 0.0) {
      char rating[32];
      std::snprintf(rating, sizeof(rating), "%.2f", request.difficulty);
      argv.push_back(std::string("difficulty=") + rating);
    }
    if (request.seed != 0) argv.push_back("seed=" + std::to_string(request.seed));
    argv.push_back("export_osz=true");

    platform::Process process;
    // Python writes to a pipe in blocks unless it is told not to: without
    // this the progress would arrive in one piece at the end, or not at all.
    if (!process.start(argv, {{"PYTHONUNBUFFERED", "1"}}, &result->error)) {
      return fail(result->error, directory);
    }

    const auto started = std::chrono::steady_clock::now();
    std::string tail;  // the last of what it printed, for the error
    double shown = -1.0;
    std::string shown_stage;
    for (;;) {
      std::string chunk;
      const bool more = process.read(&chunk, 100);
      if (!chunk.empty()) {
        tail += chunk;
        if (tail.size() > 1500) tail.erase(0, tail.size() - 1500);
        double fraction = 0.0;
        std::string stage;
        if (watch.progress && parse_progress(chunk, &fraction, &stage) &&
            (fraction != shown || stage != shown_stage)) {
          shown = fraction;
          shown_stage = stage;
          watch.progress(fraction, stage);
        }
      }
      if (watch.cancel != nullptr && watch.cancel->load()) {
        process.kill();
        process.wait();
        return fail("cancelled", directory);
      }
      if (settings_.timeout_s > 0) {
        const auto took = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now() - started);
        if (took.count() >= settings_.timeout_s) {
          process.kill();
          process.wait();
          return fail("the generator took longer than " + std::to_string(settings_.timeout_s) +
                          " seconds",
                      directory);
        }
      }
      if (!more) break;
    }

    const int status = process.wait();
    if (status != 0) {
      std::string why = "the generator exited with status " + std::to_string(status);
      if (status == 127) why += " (the program was not found)";
      for (char& c : tail) {
        if (c == '\r') c = '\n';
      }
      if (!tail.empty()) why += ": " + tail;
      return fail(why, directory);
    }

    // The result is the one file it left in the directory.
    std::vector<fs::path> packages;
    std::vector<fs::path> charts;
    std::error_code listed;
    for (const fs::directory_entry& entry : fs::directory_iterator(directory, listed)) {
      std::string extension = entry.path().extension().string();
      for (char& c : extension) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      if (extension == ".osz") packages.push_back(entry.path());
      if (extension == ".osu") charts.push_back(entry.path());
    }
    if (packages.empty() && charts.empty()) {
      return fail("the generator wrote no beatmap", directory);
    }
    if (packages.size() + charts.size() > 1) {
      return fail("the generator wrote more than one file", directory);
    }
    if (!packages.empty()) {
      // The package stays where it is: the caller takes it from there.
      result->osz_path = packages.front().string();
    } else {
      std::ifstream in(charts.front(), std::ios::binary);
      result->osu.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
      std::error_code ignored;
      fs::remove_all(directory, ignored);
    }
    if (watch.progress) watch.progress(1.0, "done");
    return true;
  }

 private:
  Settings settings_;
};

}  // namespace

std::unique_ptr<ChartGenerator> make_mapperatorinator_generator(const Settings& settings,
                                                                std::string* error) {
  if (settings.model.empty()) {
    if (error != nullptr) {
      *error = "the Mapperatorinator backend needs [generator] model to name the trained model";
    }
    return nullptr;
  }
  if (settings.script.empty()) {
    if (error != nullptr) {
      *error = "the Mapperatorinator backend needs [generator] script to name its inference.py";
    }
    return nullptr;
  }
  Settings ready = settings;
  if (ready.command.empty()) ready.command = "python";
  return std::make_unique<MapperatorinatorGenerator>(std::move(ready));
}

}  // namespace harker::generator
