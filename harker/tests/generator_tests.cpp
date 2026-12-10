// Tests for the chart generator seam: the registry, the reference backend, the
// checks a generated chart has to pass, and the choice of a chart's source. No
// SDL, no OS headers: this must build and run anywhere.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>

#include "app/chart_source.hpp"
#include "app/config.hpp"
#include "core/chart.hpp"
#include "generator/generator.hpp"

using namespace harker;
using namespace harker::app;
using namespace harker::generator;

namespace {

int g_checks = 0;
int g_failures = 0;

#define CHECK(cond)                                                 \
  do {                                                              \
    ++g_checks;                                                     \
    if (!(cond)) {                                                  \
      ++g_failures;                                                 \
      std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    }                                                               \
  } while (0)

template <typename A, typename B>
void check_eq(const A& actual, const B& expected, const char* actual_expr, const char* file,
              int line) {
  ++g_checks;
  if (!(actual == expected)) {
    ++g_failures;
    std::ostringstream os;
    os << actual << " vs " << expected;
    std::printf("  FAIL %s:%d: %s == expected (%s)\n", file, line, actual_expr, os.str().c_str());
  }
}

#define CHECK_EQ(actual, expected) check_eq((actual), (expected), #actual, __FILE__, __LINE__)

// The tests work in a directory of their own next to the test binary.
const std::string kDir = "harker_generator_tests.tmp";

std::string path(const std::string& name) { return kDir + "/" + name; }

void write(const std::string& name, const std::string& content) {
  std::ofstream out(path(name), std::ios::binary);
  out << content;
}

std::string read(const std::string& name) {
  std::ifstream in(path(name), std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::string absolute(const std::string& p) {
  return std::filesystem::absolute(p).lexically_normal().string();
}

std::string le32(std::uint32_t value) {
  std::string bytes(4, '\0');
  for (int i = 0; i < 4; ++i) bytes[static_cast<std::size_t>(i)] = static_cast<char>(value >> (8 * i));
  return bytes;
}

std::string le16(std::uint16_t value) {
  std::string bytes(2, '\0');
  for (int i = 0; i < 2; ++i) bytes[static_cast<std::size_t>(i)] = static_cast<char>(value >> (8 * i));
  return bytes;
}

// A WAV header for 16-bit mono at 48 kHz with `seconds` of silence.
std::string wav(std::uint32_t seconds) {
  const std::uint32_t data = seconds * 48000u * 2u;
  return "RIFF" + le32(36 + data) + "WAVE" + "fmt " + le32(16) + le16(1) + le16(1) + le32(48000) +
         le32(96000) + le16(2) + le16(16) + "data" + le32(data) + std::string(data, '\0');
}

// A beatmap with three taps and a hold, on `columns` columns, naming `audio`
// as its audio file. Its last note ends at 3500 ms.
std::string beatmap(const std::string& audio, int columns = 4) {
  return "osu file format v14\n"
         "\n"
         "[General]\n"
         "AudioFilename: " + audio + "\n"
         "Mode: 3\n"
         "\n"
         "[Difficulty]\n"
         "CircleSize: " + std::to_string(columns) + "\n"
         "\n"
         "[HitObjects]\n"
         "64,192,1000,1,0,0:0:0:0:\n"
         "192,192,1500,1,0,0:0:0:0:\n"
         "320,192,2000,128,0,3000:0:0:0:0:\n"
         "448,192,2500,1,0,0:0:0:0:\n"
         "448,192,3500,1,0,0:0:0:0:\n";
}

// The header and the hit objects of a beatmap with `objects` after them.
std::string beatmap_with(const std::string& audio, const std::string& objects) {
  return "osu file format v14\n"
         "[General]\n"
         "AudioFilename: " + audio + "\n"
         "Mode: 3\n"
         "[Difficulty]\n"
         "CircleSize: 4\n"
         "[HitObjects]\n" + objects;
}

Chart parse(const std::string& text) {
  std::istringstream in(text);
  return parse_osu(in);
}

void test_registry() {
  Settings settings;
  std::string error;

  settings.backend = "off";
  CHECK(make_generator(settings, &error) == nullptr);
  CHECK(!error.empty());

  settings.backend = "nope";
  CHECK(make_generator(settings, &error) == nullptr);
  CHECK(error.find("canned") != std::string::npos);

  // "auto" picks the one that can be set up: Mapperatorinator, which makes
  // charts and needs a model. The reference backend only repeats a chart, so
  // it is never what "auto" means.
  settings.backend = "auto";
  CHECK(make_generator(settings, &error) == nullptr);
  CHECK(error.find("model") != std::string::npos);
  CHECK_EQ(available_generators().size(), std::size_t{1});
  if (available_generators().size() == 1) {
    CHECK_EQ(available_generators()[0], std::string("mapperatorinator"));
  }

  settings.backend = "canned";
  CHECK(make_generator(settings, &error) == nullptr);  // no .osu named
  CHECK(!error.empty());

  write("template.osu", beatmap("song.wav"));
  settings.model = path("template.osu");
  const std::unique_ptr<ChartGenerator> generator = make_generator(settings, &error);
  CHECK(generator != nullptr);
  if (generator == nullptr) return;
  CHECK_EQ(std::string(generator->name()), std::string("canned"));

  Result result;
  CHECK(generator->generate(Request{}, Watch{}, &result));
  CHECK_EQ(result.osu, read("template.osu"));
  CHECK(result.error.empty());

  // The fingerprint follows the file's content.
  const std::string before = generator->fingerprint();
  write("template.osu", beatmap("song.wav") + "// changed\n");
  CHECK(generator->fingerprint() != before);
}

#if !defined(_WIN32)
// A stand-in for the model, as a shell script: it writes down what it was
// given, prints a progress bar the way the model does, and then does what
// `body` says with $out, the directory it was told to write into.
std::string fake_model(const std::string& body, bool slow = false) {
  const std::string argv = absolute(path("argv.txt"));
  // A model takes minutes between two lines of its bar; `slow` stands in for
  // that. Without it the three lines are in the pipe before they are read,
  // and only the last of them is seen, as it would be in the game too.
  const std::string pause = slow ? "sleep 1\n" : "";
  const std::string script =
      "#!/bin/sh\n"
      "for a in \"$@\"; do\n"
      "  case \"$a\" in output_path=*) out=${a#output_path=} ;; esac\n"
      "done\n"
      "out=${out#\\'}; out=${out%\\'}\n"
      "printf '%s\\n' \"$@\" > \"" + argv + "\"\n"
      "echo \"PYTHONUNBUFFERED=$PYTHONUNBUFFERED\" >> \"" + argv + "\"\n"
      "printf 'Refine:   0%%|          | 0/2 [00:00<?, ?it/s]\\r' >&2\n" + pause +
      "printf 'Refine:  50%%|#####     | 1/2 [00:01<00:01, 1.00it/s]\\r' >&2\n" + pause +
      "printf 'Refine: 100%%|##########| 2/2 [00:02<00:00, 1.00it/s]\\n' >&2\n" +
      body;
  write("fake_model.sh", script);
  return absolute(path("fake_model.sh"));
}

void test_mapperatorinator_backend() {
  Settings settings;
  settings.backend = "mapperatorinator";
  settings.command = "/bin/sh";
  settings.model = path("model.ckpt");
  std::string error;

  // Without a model there is nothing to run.
  Settings bare = settings;
  bare.model.clear();
  CHECK(make_generator(bare, &error) == nullptr);
  CHECK(error.find("model") != std::string::npos);

  Request request;
  request.audio_path = absolute(path("song.wav"));
  request.difficulty = 5.5;
  request.seed = 7;

  // A package comes back as a path, in a directory that holds nothing else.
  {
    settings.script = fake_model("printf 'x' > \"$out/beatmap0123.osz\"\n", true);
    const std::unique_ptr<ChartGenerator> generator = make_generator(settings, &error);
    CHECK(generator != nullptr);
    if (generator == nullptr) return;
    CHECK_EQ(std::string(generator->name()), std::string("mapperatorinator"));
    CHECK(generator->fingerprint().find("model.ckpt") != std::string::npos);

    std::vector<double> fractions;
    std::vector<std::string> stages;
    Watch watch;
    watch.progress = [&](double fraction, const std::string& stage) {
      fractions.push_back(fraction);
      stages.push_back(stage);
    };
    Result result;
    CHECK(generator->generate(request, watch, &result));
    CHECK(result.error.empty());
    CHECK(result.osu.empty());
    CHECK(!result.osz_path.empty());
    if (!result.osz_path.empty()) {
      CHECK(std::filesystem::exists(result.osz_path));
      CHECK_EQ(result.osz_path.substr(result.osz_path.size() - 4), std::string(".osz"));
      int files = 0;
      for (const auto& entry : std::filesystem::directory_iterator(
               std::filesystem::path(result.osz_path).parent_path())) {
        (void)entry;
        ++files;
      }
      CHECK_EQ(files, 1);
      std::filesystem::remove(result.osz_path);
      std::filesystem::remove(std::filesystem::path(result.osz_path).parent_path());
    }
    // The bar it printed was read: half way, then done.
    CHECK(fractions.size() >= 2);
    CHECK(std::find(fractions.begin(), fractions.end(), 0.5) != fractions.end());
    if (!fractions.empty()) CHECK_EQ(fractions.back(), 1.0);
    if (!stages.empty()) CHECK_EQ(stages.front(), std::string("Refine"));

    // What it was given.
    const std::string argv = read("argv.txt");
    CHECK(argv.find("audio_path='" + request.audio_path + "'") != std::string::npos);
    CHECK(argv.find("model_path='" + settings.model + "'") != std::string::npos);
    CHECK(argv.find("export_osz=true") != std::string::npos);
    CHECK(argv.find("gamemode=3") != std::string::npos);
    CHECK(argv.find("keycount=4") != std::string::npos);
    CHECK(argv.find("difficulty=5.50") != std::string::npos);
    CHECK(argv.find("seed=7") != std::string::npos);
    CHECK(argv.find("PYTHONUNBUFFERED=1") != std::string::npos);
  }

  // A chart as text comes back as text.
  {
    write("template.osu", beatmap("song.wav"));
    settings.script = fake_model("cat \"" + absolute(path("template.osu")) + "\" > \"$out/beatmap0123.osu\"\n");
    const std::unique_ptr<ChartGenerator> generator = make_generator(settings, &error);
    CHECK(generator != nullptr);
    if (generator == nullptr) return;
    Result result;
    CHECK(generator->generate(request, Watch{}, &result));
    CHECK_EQ(result.osu, read("template.osu"));
    CHECK(result.osz_path.empty());
  }

  // One that fails says so, with what it printed.
  {
    settings.script = fake_model("echo \"the model fell over\" >&2\nexit 3\n");
    const std::unique_ptr<ChartGenerator> generator = make_generator(settings, &error);
    CHECK(generator != nullptr);
    if (generator == nullptr) return;
    Result result;
    CHECK(!generator->generate(request, Watch{}, &result));
    CHECK(result.error.find("status 3") != std::string::npos);
    CHECK(result.error.find("fell over") != std::string::npos);
  }

  // A program that is not there.
  {
    settings.script = fake_model("exit 0\n");
    Settings missing = settings;
    missing.command = "/nonexistent/program";
    const std::unique_ptr<ChartGenerator> generator = make_generator(missing, &error);
    CHECK(generator != nullptr);
    if (generator == nullptr) return;
    Result result;
    CHECK(!generator->generate(request, Watch{}, &result));
    CHECK(result.error.find("not found") != std::string::npos);
  }

  // One that is cancelled stops, and does not wait for it to end.
  {
    settings.script = fake_model("sleep 30\n");
    const std::unique_ptr<ChartGenerator> generator = make_generator(settings, &error);
    CHECK(generator != nullptr);
    if (generator == nullptr) return;
    std::atomic<bool> cancel{false};
    Watch watch;
    watch.cancel = &cancel;
    watch.progress = [&](double, const std::string&) { cancel = true; };
    Result result;
    const auto started = std::chrono::steady_clock::now();
    CHECK(!generator->generate(request, watch, &result));
    const auto took = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now() - started);
    CHECK_EQ(result.error, std::string("cancelled"));
    CHECK(took.count() < 10);
  }

  // One that takes too long is stopped.
  {
    settings.script = fake_model("sleep 30\n");
    settings.timeout_s = 1;
    const std::unique_ptr<ChartGenerator> generator = make_generator(settings, &error);
    CHECK(generator != nullptr);
    if (generator == nullptr) return;
    Result result;
    const auto started = std::chrono::steady_clock::now();
    CHECK(!generator->generate(request, Watch{}, &result));
    const auto took = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now() - started);
    CHECK(result.error.find("longer than 1") != std::string::npos);
    CHECK(took.count() < 10);
  }
}
#endif

void test_check_generated() {
  std::string error;

  CHECK(check_generated(parse(beatmap("song.wav")), "song.wav", millis(4000), &error));
  CHECK(error.empty());
  // The length of the audio is optional.
  CHECK(check_generated(parse(beatmap("song.wav")), "song.wav", 0, &error));

  CHECK(!check_generated(parse(beatmap("elsewhere.wav")), "song.wav", 0, &error));
  CHECK(error.find("AudioFilename") != std::string::npos);

  CHECK(!check_generated(parse(beatmap("song.wav", 7)), "song.wav", 0, &error));
  CHECK(error.find("columns") != std::string::npos);

  CHECK(!check_generated(parse(beatmap_with("song.wav", "")), "song.wav", 0, &error));
  CHECK(error.find("no notes") != std::string::npos);

  CHECK(!check_generated(parse(beatmap_with("song.wav", "64,192,-5,1,0,0:0:0:0:\n")), "song.wav",
                         0, &error));
  CHECK(error.find("negative") != std::string::npos);

  // Two taps on one lane closer than a key can be pressed again.
  CHECK(!check_generated(
      parse(beatmap_with("song.wav", "64,192,1000,1,0,0:0:0:0:\n64,192,1010,1,0,0:0:0:0:\n")),
      "song.wav", 0, &error));
  CHECK(error.find("lane 0") != std::string::npos);
  CHECK(check_generated(
      parse(beatmap_with("song.wav", "64,192,1000,1,0,0:0:0:0:\n64,192,1100,1,0,0:0:0:0:\n")),
      "song.wav", 0, &error));

  // A tap inside a hold on the same lane: the hold has to be let go first.
  CHECK(!check_generated(parse(beatmap_with("song.wav",
                                            "64,192,1000,128,0,3000:0:0:0:0:\n"
                                            "64,192,1500,1,0,0:0:0:0:\n")),
                         "song.wav", 0, &error));
  CHECK(error.find("lane 0") != std::string::npos);
  // The same notes on different lanes are a chord, not a problem.
  CHECK(check_generated(parse(beatmap_with("song.wav",
                                           "64,192,1000,128,0,3000:0:0:0:0:\n"
                                           "192,192,1500,1,0,0:0:0:0:\n")),
                        "song.wav", 0, &error));

  // Notes after the end of the audio would be played in silence. A little
  // slack covers the rounding to whole milliseconds.
  CHECK(!check_generated(parse(beatmap("song.wav")), "song.wav", millis(2000), &error));
  CHECK(error.find("audio") != std::string::npos);
  CHECK(check_generated(parse(beatmap("song.wav")), "song.wav", millis(3450), &error));
  CHECK(!check_generated(parse(beatmap("song.wav")), "song.wav", millis(3000), &error));
}

void test_wav_duration() {
  write("one.wav", wav(1));
  CHECK_EQ(wav_duration(path("one.wav")), kMicrosPerSecond);
  write("three.wav", wav(3));
  CHECK_EQ(wav_duration(path("three.wav")), 3 * kMicrosPerSecond);

  write("not.wav", "this is not a WAV file at all");
  CHECK_EQ(wav_duration(path("not.wav")), SongTime{0});
  CHECK_EQ(wav_duration(path("missing.wav")), SongTime{0});
}

void test_load_chart_source() {
  const Config config = Config::defaults();
  ChartSource source;
  std::string error;

  // Nothing asked for: the built-in demo, with no audio file.
  CHECK(load_chart_source(config, "", "", &source, &error));
  CHECK(source.origin == ChartSource::Origin::Demo);
  CHECK(source.audio_path.empty());
  CHECK(!source.chart.notes.empty());

  // A chart file plays the audio it names, next to itself.
  write("song.osu", beatmap("song.wav"));
  write("song.wav", wav(4));
  CHECK(load_chart_source(config, path("song.osu"), "", &source, &error));
  CHECK(source.origin == ChartSource::Origin::File);
  CHECK_EQ(source.audio_path, absolute(path("song.wav")));
  CHECK_EQ(source.chart.notes.size(), std::size_t{5});

  // An audio file on the command line wins over the one the chart names.
  write("other.wav", wav(4));
  CHECK(load_chart_source(config, path("song.osu"), path("other.wav"), &source, &error));
  CHECK_EQ(source.audio_path, absolute(path("other.wav")));

  // An audio file alone needs a generator, and the default build has none.
  CHECK(!load_chart_source(config, "", path("song.wav"), &source, &error));
  CHECK(!error.empty());

  // The reference backend stands in for a model.
  Config generating = config;
  generating.generator.backend = "canned";
  generating.generator.model = path("song.osu");
  CHECK(load_chart_source(generating, "", path("song.wav"), &source, &error));
  CHECK(source.origin == ChartSource::Origin::Generator);
  CHECK_EQ(source.audio_path, absolute(path("song.wav")));
  CHECK_EQ(source.chart.notes.size(), std::size_t{5});
  CHECK_EQ(source.chart.hold_count(), std::size_t{1});

  // A chart made for another song is not accepted.
  write("wrong.osu", beatmap("elsewhere.wav"));
  generating.generator.model = path("wrong.osu");
  CHECK(!load_chart_source(generating, "", path("song.wav"), &source, &error));
  CHECK(error.find("AudioFilename") != std::string::npos);

  // Nor is one with the wrong number of columns.
  write("seven.osu", beatmap("song.wav", 7));
  generating.generator.model = path("seven.osu");
  CHECK(!load_chart_source(generating, "", path("song.wav"), &source, &error));
  CHECK(error.find("columns") != std::string::npos);

  // A malformed chart is an error, not a crash.
  write("broken.osu", "osu file format v14\n[General]\nMode: 0\n");
  generating.generator.model = path("broken.osu");
  CHECK(!load_chart_source(generating, "", path("song.wav"), &source, &error));

  // An audio file that is not there.
  generating.generator.model = path("song.osu");
  CHECK(!load_chart_source(generating, "", path("missing.wav"), &source, &error));
  CHECK(!error.empty());
}

void test_generate_chart_file() {
  Config config = Config::defaults();
  config.generator.backend = "canned";
  config.generator.model = path("song.osu");
  std::string error;

  CHECK(generate_chart_file(config, path("song.wav"), path("out.osu"), &error));
  // The text is written as the generator returned it.
  CHECK_EQ(read("out.osu"), read("song.osu"));

  // A chart that is rejected is not written.
  std::filesystem::remove(path("out.osu"));
  config.generator.model = path("wrong.osu");
  CHECK(!generate_chart_file(config, path("song.wav"), path("out.osu"), &error));
  CHECK(!std::filesystem::exists(path("out.osu")));

  // The length of the audio is checked when it can be read: this chart goes
  // to 3.5 s and the audio is 1 s.
  write("one.osu", beatmap("one.wav"));
  write("one.wav", wav(1));
  config.generator.model = path("one.osu");
  CHECK(!generate_chart_file(config, path("one.wav"), path("out.osu"), &error));
  CHECK(error.find("audio") != std::string::npos);
  CHECK(!std::filesystem::exists(path("out.osu")));

  // A file that cannot be written says so.
  config.generator.model = path("song.osu");
  CHECK(!generate_chart_file(config, path("song.wav"), path("no-such-directory/out.osu"), &error));
  CHECK(!error.empty());
}

}  // namespace

int main() {
  std::filesystem::remove_all(kDir);
  std::filesystem::create_directories(kDir);

  struct Test {
    const char* name;
    void (*run)();
  };
  const Test tests[] = {
      {"registry", test_registry},
#if !defined(_WIN32)
      {"mapperatorinator", test_mapperatorinator_backend},
#endif
      {"check_generated", test_check_generated},
      {"wav_duration", test_wav_duration},
      {"load_chart_source", test_load_chart_source},
      {"generate_chart_file", test_generate_chart_file},
  };
  for (const Test& test : tests) {
    const int before = g_failures;
    test.run();
    std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", test.name);
  }

  std::filesystem::remove_all(kDir);
  std::printf("%d checks, %d failures\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
