#include "app/config.hpp"

#include <cerrno>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <system_error>

#include "core/chart.hpp"

namespace harker::app {
namespace {

std::string_view trim(std::string_view s) {
  const std::size_t first = s.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos) return {};
  const std::size_t last = s.find_last_not_of(" \t\r\n");
  return s.substr(first, last - first + 1);
}

bool to_int(std::string_view s, int& out) {
  s = trim(s);
  if (s.empty()) return false;
  int value = 0;
  for (const char c : s) {
    if (c < '0' || c > '9') return false;
    value = value * 10 + (c - '0');
  }
  out = value;
  return true;
}

// A whole number, with an optional minus sign in front.
bool to_signed(std::string_view s, int& out) {
  const bool negative = !s.empty() && s.front() == '-';
  if (negative) s.remove_prefix(1);
  int value = 0;
  if (!to_int(s, value)) return false;
  out = negative ? -value : value;
  return true;
}

// A decimal number such as "1.0" or "2.5", with an optional minus sign.
bool to_decimal(std::string_view s, float& out) {
  const bool negative = !s.empty() && s.front() == '-';
  if (negative) s.remove_prefix(1);
  const std::size_t point = s.find('.');
  if (point == std::string_view::npos) {
    int whole = 0;
    if (!to_int(s, whole)) return false;
    out = static_cast<float>(whole);
  } else {
    int whole = 0;
    int fraction = 0;
    if (!to_int(s.substr(0, point), whole) || !to_int(s.substr(point + 1), fraction)) return false;
    // The digits after the point, as a fraction of one: "25" is 0.25.
    const int digits = static_cast<int>(s.size() - point - 1);
    float part = static_cast<float>(fraction);
    for (int i = 0; i < digits; ++i) part /= 10.0f;
    out = static_cast<float>(whole) + part;
  }
  if (negative) out = -out;
  return true;
}

bool to_bool(std::string_view s, bool& out) {
  if (s == "0") {
    out = false;
    return true;
  }
  if (s == "1") {
    out = true;
    return true;
  }
  return false;
}

// A number such as "5.5" or "10", read the way the standard library rounds:
// the text shortest_number() writes reads back as the same double.
bool to_double(std::string_view s, double& out) {
  s = trim(s);
  if (s.empty()) return false;
  const char* first = s.data();
  const char* last = s.data() + s.size();
  const auto result = std::from_chars(first, last, out);
  return result.ec == std::errc{} && result.ptr == last;
}

// The shortest text that reads back as the same number.
std::string shortest_number(double value) {
  char text[40];
  const auto result = std::to_chars(text, text + sizeof(text), value);
  return std::string(text, result.ptr);
}

[[noreturn]] void fail(const std::string& path, std::size_t line_no, const std::string& what) {
  throw std::runtime_error(path + ":" + std::to_string(line_no) + ": " + what);
}

// Reads one "setting value" line of the [menu] section. Returns false when
// `key` is not a setting; throws when it is one but the value is wrong.
bool read_menu_setting(const std::string& path, std::size_t line_no, const std::string& key,
                       const std::string& value, MenuSettings& menu) {
  int number = 0;
  if (key == "language") {
    if (value != "english" && value != "chinese") {
      fail(path, line_no, "language must be english or chinese");
    }
    menu.language = value;
  } else if (key == "background") {
    menu.background = value;
  } else if (key == "master_volume" || key == "music_volume" || key == "hit_sound_volume") {
    if (!to_int(value, number) || number < 0 || number > 100) {
      fail(path, line_no, key + " must be a number from 0 to 100");
    }
    if (key == "master_volume") menu.master_volume = number;
    if (key == "music_volume") menu.music_volume = number;
    if (key == "hit_sound_volume") menu.hit_sound_volume = number;
  } else if (key == "scroll_speed") {
    if (!to_decimal(value, menu.scroll_speed) || menu.scroll_speed < 0.5f || menu.scroll_speed > 3.0f) {
      fail(path, line_no, "scroll_speed must be a number from 0.5 to 3.0");
    }
  } else if (key == "offset_ms") {
    if (!to_signed(value, number) || number < -100 || number > 100) {
      fail(path, line_no, "offset_ms must be a number from -100 to 100");
    }
    menu.offset_ms = number;
  } else if (key == "fullscreen" || key == "show_fps") {
    bool flag = false;
    if (!to_bool(value, flag)) fail(path, line_no, key + " must be 0 or 1");
    if (key == "fullscreen") menu.fullscreen = flag;
    if (key == "show_fps") menu.show_fps = flag;
  } else if (key == "debug") {
    bool flag = false;
    if (!to_bool(value, flag)) fail(path, line_no, key + " must be 0 or 1");
    menu.debug = flag;
  } else if (key == "music_dir") {
    if (value.empty()) fail(path, line_no, "music_dir must not be empty");
    menu.music_dir = value;
  } else if (key == "notes") {
    if (value != "normal" && value != "hidden") fail(path, line_no, "notes must be normal or hidden");
    menu.notes = value;
  } else if (key == "quality") {
    if (!to_int(value, number) || number < 0 || number > 2) {
      fail(path, line_no, "quality must be 0, 1 or 2");
    }
    menu.quality = number;
  } else {
    return false;
  }
  return true;
}

// Reads one "setting value" line of the [generator] section. Returns false
// when `key` is not a setting; throws when it is one but the value is wrong.
bool read_generator_setting(const std::string& path, std::size_t line_no, const std::string& key,
                            const std::string& value, generator::Settings& settings) {
  int number = 0;
  if (key == "backend") {
    settings.backend = value;
  } else if (key == "difficulty") {
    double rating = 0.0;
    // Written so that a "nan" is out of range too: it compares false with everything.
    if (!to_double(value, rating) || !(rating >= 0.0 && rating <= 10.0)) {
      fail(path, line_no, "difficulty must be a number from 0 to 10");
    }
    settings.difficulty = rating;
  } else if (key == "seed") {
    if (!to_int(value, number)) fail(path, line_no, "seed must be a whole number");
    settings.seed = static_cast<std::uint64_t>(number);
  } else if (key == "timeout_s") {
    if (!to_int(value, number)) fail(path, line_no, "timeout_s must be a whole number");
    settings.timeout_s = number;
  } else if (key == "model") {
    settings.model = value;
  } else if (key == "endpoint") {
    settings.endpoint = value;
  } else if (key == "command") {
    settings.command = value;
  } else if (key == "cache_dir") {
    settings.cache_dir = value;
  } else if (key == "script") {
    settings.script = value;
  } else if (key == "lora") {
    settings.lora = value;
  } else {
    return false;
  }
  return true;
}

}  // namespace

Config Config::defaults() {
  Config config;
  // The names are spelled the way SDL spells them, because they are drawn
  // under the lanes.
  config.keymap.bindings = {{"D", 0}, {"F", 1}, {"J", 2}, {"K", 3}};
  return config;
}

Config Config::load(const std::string& path, std::string* error) {
  errno = 0;
  std::ifstream in(path);
  if (!in) {
    if (errno == 0 || errno == ENOENT) {
      // No configuration file is the normal case, not a failure.
      if (error != nullptr) error->clear();
      return defaults();
    }
    if (error != nullptr) {
      *error = "cannot open " + path + ": " + std::strerror(errno);
    }
    return defaults();
  }

  Config config;
  bool has_keys = false;
  std::string section;
  std::string raw;
  std::size_t line_no = 0;

  while (std::getline(in, raw)) {
    ++line_no;
    const std::string_view line = trim(raw);
    if (line.empty() || line.starts_with('#')) continue;

    if (line.starts_with('[') && line.ends_with(']')) {
      section = std::string(line.substr(1, line.size() - 2));
      if (section == "keys") {
        has_keys = true;
      } else if (section == "columns") {
        config.has_columns = true;
      } else if (section != "menu" && section != "generator") {
        fail(path, line_no, "unknown section [" + section + "]");
      }
      continue;
    }

    std::vector<std::string> fields;
    {
      std::istringstream stream{std::string(line)};
      std::string field;
      while (stream >> field) fields.push_back(field);
    }
    if (fields.size() < 2) {
      fail(path, line_no, "expected a setting and a value");
    }

    if (section == "keys") {
      // A key name may contain a space ("Left Shift"), so the lane is the
      // last word and everything in front of it is the name.
      const std::string& lane_text = fields.back();
      std::string key_name;
      for (std::size_t i = 0; i + 1 < fields.size(); ++i) {
        if (i > 0) key_name += " ";
        key_name += fields[i];
      }
      int lane = 0;
      if (!to_int(lane_text, lane)) fail(path, line_no, "'" + lane_text + "' is not a number");
      if (lane < 0 || lane >= kGameLanes) {
        fail(path, line_no,
             "lane " + std::to_string(lane) + " is outside the game's " +
                 std::to_string(kGameLanes) + " lanes");
      }
      config.keymap.bindings.push_back(platform::Keymap::Binding{key_name, lane});
    } else if (section == "columns") {
      if (fields.size() != 2) fail(path, line_no, "expected a column and a lane");
      int source = 0;
      if (!to_int(fields[0], source)) fail(path, line_no, "'" + fields[0] + "' is not a column number");
      int lane = 0;
      if (!to_int(fields[1], lane)) fail(path, line_no, "'" + fields[1] + "' is not a number");
      if (lane < 0 || lane >= kGameLanes) {
        fail(path, line_no,
             "lane " + std::to_string(lane) + " is outside the game's " +
                 std::to_string(kGameLanes) + " lanes");
      }
      config.columns.emplace_back(source, lane);
    } else if (section == "menu") {
      if (fields.size() != 2) fail(path, line_no, "expected a setting and a value");
      if (!read_menu_setting(path, line_no, fields[0], fields[1], config.menu)) {
        fail(path, line_no, "unknown [menu] setting '" + fields[0] + "'");
      }
    } else if (section == "generator") {
      if (fields.size() != 2) fail(path, line_no, "expected a setting and a value");
      if (!read_generator_setting(path, line_no, fields[0], fields[1], config.generator)) {
        fail(path, line_no, "unknown [generator] setting '" + fields[0] + "'");
      }
    } else {
      fail(path, line_no,
           "a value must be under a [keys], [columns], [menu] or [generator] section");
    }
  }

  // A [keys] section replaces the built-in binding, so that a file can leave
  // a key out on purpose.
  if (!has_keys) config.keymap = defaults().keymap;

  if (error != nullptr) error->clear();
  return config;
}

bool Config::save(const Config& config, const std::string& path, std::string* error) {
  const std::string temp = path + ".tmp";
  if (error != nullptr) error->clear();
  errno = 0;
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) {
      if (error != nullptr) {
        *error = "cannot write " + temp;
        if (errno != 0) *error += std::string(": ") + std::strerror(errno);
      }
      return false;
    }

    out << "# Written by harker. harker.conf.example explains the sections.\n\n[keys]\n";
    for (const platform::Keymap::Binding& binding : config.keymap.bindings) {
      out << binding.key << ' ' << binding.lane << '\n';
    }
    if (config.has_columns) {
      out << "\n[columns]\n";
      for (const auto& column : config.columns) out << column.first << ' ' << column.second << '\n';
    }
    char speed[32];
    std::snprintf(speed, sizeof(speed), "%.1f", static_cast<double>(config.menu.scroll_speed));
    out << "\n[menu]\n"
        << "language " << config.menu.language << '\n'
        << "background " << config.menu.background << '\n'
        << "master_volume " << config.menu.master_volume << '\n'
        << "music_volume " << config.menu.music_volume << '\n'
        << "hit_sound_volume " << config.menu.hit_sound_volume << '\n'
        << "scroll_speed " << speed << '\n'
        << "offset_ms " << config.menu.offset_ms << '\n'
        << "fullscreen " << (config.menu.fullscreen ? 1 : 0) << '\n'
        << "show_fps " << (config.menu.show_fps ? 1 : 0) << '\n'
        << "debug " << (config.menu.debug ? 1 : 0) << '\n'
        << "music_dir " << config.menu.music_dir << '\n'
        << "notes " << config.menu.notes << '\n'
        << "quality " << config.menu.quality << '\n';
    const generator::Settings& gen = config.generator;
    out << "\n[generator]\n"
        << "backend " << gen.backend << '\n'
        << "difficulty " << shortest_number(gen.difficulty) << '\n'
        << "seed " << gen.seed << '\n'
        << "timeout_s " << gen.timeout_s << '\n';
    // A line needs a value, so a setting that is empty is left out.
    if (!gen.model.empty()) out << "model " << gen.model << '\n';
    if (!gen.endpoint.empty()) out << "endpoint " << gen.endpoint << '\n';
    if (!gen.command.empty()) out << "command " << gen.command << '\n';
    if (!gen.cache_dir.empty()) out << "cache_dir " << gen.cache_dir << '\n';
    if (!gen.script.empty()) out << "script " << gen.script << '\n';
    if (!gen.lora.empty()) out << "lora " << gen.lora << '\n';
    out.flush();
    if (!out) {
      out.close();
      std::remove(temp.c_str());
      if (error != nullptr) *error = "cannot write " + temp;
      return false;
    }
  }

  // Rename over the destination: until this moment the old file is intact.
  if (std::rename(temp.c_str(), path.c_str()) != 0) {
    if (error != nullptr) *error = "cannot replace " + path + ": " + std::strerror(errno);
    std::remove(temp.c_str());
    return false;
  }
  return true;
}

}  // namespace harker::app
