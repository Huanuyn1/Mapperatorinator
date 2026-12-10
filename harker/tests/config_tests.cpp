// Tests for the configuration file and the key bindings. No SDL, no OS
// headers beyond the standard library: this must build anywhere.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "app/config.hpp"
#include "platform/keymap.hpp"

using namespace harker;
using namespace harker::app;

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
const std::string kDir = "harker_config_tests.tmp";

std::string path(const std::string& name) { return kDir + "/" + name; }

void write(const std::string& name, const std::string& content) {
  std::ofstream out(path(name));
  out << content;
}

bool same_keymap(const platform::Keymap& a, const platform::Keymap& b) {
  if (a.bindings.size() != b.bindings.size()) return false;
  for (std::size_t i = 0; i < a.bindings.size(); ++i) {
    if (a.bindings[i].key != b.bindings[i].key || a.bindings[i].lane != b.bindings[i].lane) {
      return false;
    }
  }
  return true;
}

bool same_generator(const generator::Settings& a, const generator::Settings& b) {
  return a.backend == b.backend && a.difficulty == b.difficulty && a.seed == b.seed &&
         a.timeout_s == b.timeout_s && a.model == b.model && a.endpoint == b.endpoint &&
         a.command == b.command && a.cache_dir == b.cache_dir;
}

bool same_config(const Config& a, const Config& b) {
  const MenuSettings& x = a.menu;
  const MenuSettings& y = b.menu;
  return same_keymap(a.keymap, b.keymap) && a.columns == b.columns &&
         a.has_columns == b.has_columns && x.language == y.language &&
         x.background == y.background && x.master_volume == y.master_volume &&
         x.music_volume == y.music_volume && x.hit_sound_volume == y.hit_sound_volume &&
         x.scroll_speed == y.scroll_speed && x.offset_ms == y.offset_ms &&
         x.fullscreen == y.fullscreen && x.show_fps == y.show_fps && x.notes == y.notes &&
         x.quality == y.quality && same_generator(a.generator, b.generator);
}

Config sample() {
  Config config = Config::defaults();
  config.keymap.bindings = {{"Left Shift", 0}, {"D", 1}, {";", 2}, {"Space", 3}};
  config.columns = {{0, 0}, {2, 1}, {4, 2}, {6, 3}};
  config.has_columns = true;
  config.menu.language = "chinese";
  config.menu.background = "night";
  config.menu.master_volume = 33;
  config.menu.music_volume = 0;
  config.menu.hit_sound_volume = 100;
  config.menu.scroll_speed = 2.5f;
  config.menu.offset_ms = -30;
  config.menu.fullscreen = true;
  config.menu.show_fps = false;
  config.menu.notes = "hidden";
  config.menu.quality = 2;
  config.generator.backend = "canned";
  config.generator.difficulty = 5.5;
  config.generator.seed = 1234;
  config.generator.timeout_s = 0;
  config.generator.model = "/srv/models/v32";
  config.generator.endpoint = "http://127.0.0.1:8000";
  config.generator.command = "/srv/venv/bin/python";
  config.generator.cache_dir = ".harker/charts";
  return config;
}

bool load_throws(const std::string& content) {
  write("bad.conf", content);
  try {
    Config::load(path("bad.conf"), nullptr);
  } catch (const std::runtime_error&) {
    return true;
  }
  return false;
}

void test_defaults_without_a_file() {
  std::filesystem::remove(path("missing.conf"));
  std::string error = "not empty";
  const Config config = Config::load(path("missing.conf"), &error);
  CHECK(error.empty());
  CHECK(same_config(config, Config::defaults()));
  CHECK_EQ(config.keymap.bindings.size(), std::size_t{4});
  CHECK_EQ(config.menu.language, std::string("english"));
  CHECK_EQ(config.menu.background, std::string("day"));
  CHECK(!config.has_columns);
}

void test_save_load_round_trip() {
  const Config config = sample();
  std::string error = "not empty";
  CHECK(Config::save(config, path("round.conf"), &error));
  CHECK(error.empty());
  // The file was replaced, not left next to a temporary one.
  CHECK(!std::filesystem::exists(path("round.conf.tmp")));

  const Config back = Config::load(path("round.conf"), &error);
  CHECK(error.empty());
  CHECK(same_config(back, config));
  CHECK_EQ(back.keymap.bindings[0].key, std::string("Left Shift"));
  CHECK_EQ(back.keymap.bindings[2].key, std::string(";"));
  CHECK_EQ(back.menu.scroll_speed, 2.5f);
  CHECK_EQ(back.menu.offset_ms, -30);
  CHECK_EQ(back.generator.difficulty, 5.5);
  CHECK_EQ(back.generator.seed, std::uint64_t{1234});
  CHECK_EQ(back.generator.timeout_s, 0);
  CHECK_EQ(back.generator.command, std::string("/srv/venv/bin/python"));
}

void test_save_replaces_and_keeps_sections() {
  Config first = sample();
  std::string error;
  CHECK(Config::save(first, path("twice.conf"), &error));

  // A second save without [columns] leaves the old one out.
  Config second = Config::defaults();
  second.keymap.bindings = {{"A", 0}};
  second.menu.quality = 0;
  CHECK(Config::save(second, path("twice.conf"), &error));
  const Config back = Config::load(path("twice.conf"), &error);
  CHECK(same_config(back, second));
  CHECK(!back.has_columns);

  std::ifstream in(path("twice.conf"));
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  CHECK(text.find("[keys]") != std::string::npos);
  CHECK(text.find("[menu]") != std::string::npos);
  CHECK(text.find("[generator]") != std::string::npos);
  CHECK(text.find("[columns]") == std::string::npos);
  // A setting with no value is left out rather than written as an empty one.
  CHECK(text.find("\nmodel ") == std::string::npos);
  CHECK(text.find("\nendpoint ") == std::string::npos);
  // The defaults must not leak into a file that sets its own keys.
  CHECK(text.find("\nD ") == std::string::npos);
}

void test_load_rejects_what_it_does_not_know() {
  CHECK(load_throws("[nope]\n"));
  CHECK(load_throws("d 0\n"));                        // a value outside a section
  CHECK(load_throws("[keys]\nd 9\n"));                // lane outside the game
  CHECK(load_throws("[keys]\nd\n"));                  // no lane
  CHECK(load_throws("[keys]\nd x\n"));                // lane is not a number
  CHECK(load_throws("[menu]\nlanguage klingon\n"));
  CHECK(load_throws("[menu]\nnotes loud\n"));
  CHECK(load_throws("[menu]\nmaster_volume 200\n"));
  CHECK(load_throws("[menu]\nscroll_speed fast\n"));
  CHECK(load_throws("[menu]\nscroll_speed 9\n"));
  CHECK(load_throws("[menu]\noffset_ms 150\n"));
  CHECK(load_throws("[menu]\nfullscreen yes\n"));
  CHECK(load_throws("[menu]\nquality 5\n"));
  CHECK(load_throws("[menu]\ncolour red\n"));         // not a setting
  CHECK(load_throws("[menu]\nlanguage\n"));           // no value
  CHECK(load_throws("[generator]\nmodel\n"));         // no value
  CHECK(load_throws("[generator]\nweights big\n"));   // not a setting
  CHECK(load_throws("[generator]\ndifficulty hard\n"));
  CHECK(load_throws("[generator]\ndifficulty 11\n"));
  CHECK(load_throws("[generator]\ndifficulty -1\n"));
  CHECK(load_throws("[generator]\ndifficulty nan\n"));
  CHECK(load_throws("[generator]\ndifficulty inf\n"));
  CHECK(load_throws("[generator]\nseed -1\n"));
  CHECK(load_throws("[generator]\nseed many\n"));
  CHECK(load_throws("[generator]\ntimeout_s soon\n"));
}

void test_load_reads_what_it_knows() {
  write("good.conf",
        "# comment\n"
        "[keys]\n"
        "d 0\n"
        "left shift 1\n"
        "\n"
        "[menu]\n"
        "language chinese\n"
        "background none\n"
        "scroll_speed 0.5\n"
        "offset_ms -100\n"
        "show_fps 0\n"
        "quality 2\n"
        "\n"
        "[generator]\n"
        "backend canned\n"
        "difficulty 7.25\n"
        "seed 42\n"
        "timeout_s 90\n"
        "model /srv/models/v32\n");
  std::string error;
  const Config config = Config::load(path("good.conf"), &error);
  CHECK(error.empty());
  CHECK_EQ(config.keymap.bindings.size(), std::size_t{2});
  CHECK_EQ(config.keymap.bindings[1].key, std::string("left shift"));
  CHECK_EQ(config.keymap.bindings[1].lane, 1);
  CHECK_EQ(config.menu.language, std::string("chinese"));
  CHECK_EQ(config.menu.background, std::string("none"));
  CHECK_EQ(config.menu.scroll_speed, 0.5f);
  CHECK_EQ(config.menu.offset_ms, -100);
  CHECK(!config.menu.show_fps);
  CHECK(!config.menu.fullscreen);  // untouched settings keep their defaults
  CHECK_EQ(config.menu.quality, 2);
  CHECK_EQ(config.generator.backend, std::string("canned"));
  CHECK_EQ(config.generator.difficulty, 7.25);
  CHECK_EQ(config.generator.seed, std::uint64_t{42});
  CHECK_EQ(config.generator.timeout_s, 90);
  CHECK_EQ(config.generator.model, std::string("/srv/models/v32"));
  CHECK(config.generator.endpoint.empty());  // untouched settings keep their defaults
  CHECK_EQ(config.generator.command, std::string(""));
  CHECK_EQ(config.generator.cache_dir, std::string(""));
}

void test_save_failure_says_why() {
  std::string error;
  CHECK(!Config::save(sample(), path("no-such-directory/harker.conf"), &error));
  CHECK(!error.empty());
}

void test_keymap_helpers() {
  platform::Keymap keymap;
  keymap.bindings = {{"D", 0}, {"A", 0}, {"F", 1}, {"J", 2}};
  const std::vector<std::string> lane0 = keymap.keys_for(0);
  CHECK_EQ(lane0.size(), std::size_t{2});
  CHECK_EQ(lane0[0], std::string("D"));
  CHECK_EQ(keymap_label(keymap, 0), std::string("D+1"));
  CHECK_EQ(keymap_label(keymap, 1), std::string("F"));
  CHECK_EQ(keymap_label(keymap, 3), std::string(""));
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
      {"defaults_without_a_file", test_defaults_without_a_file},
      {"save_load_round_trip", test_save_load_round_trip},
      {"save_replaces_and_keeps_sections", test_save_replaces_and_keeps_sections},
      {"load_rejects_what_it_does_not_know", test_load_rejects_what_it_does_not_know},
      {"load_reads_what_it_knows", test_load_reads_what_it_knows},
      {"save_failure_says_why", test_save_failure_says_why},
      {"keymap_helpers", test_keymap_helpers},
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
