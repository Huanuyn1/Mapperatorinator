// The key names of an SDL platform. SDL spells its keys the way the
// configuration file expects: "D", "Space", "Left Shift".

#include "platform/desktop/keymap_sdl.hpp"

#include <algorithm>
#include <vector>
#include <cctype>
#include <string>

#include "platform/keymap.hpp"

namespace harker::platform {
namespace {

// SDL names the punctuation keys after the symbol they produce. These are the
// words a person would write in a configuration file instead.
struct Alias {
  const char* alias;
  const char* name;  // the name SDL knows the key by
};

constexpr Alias kAliases[] = {
    {"semicolon", ";"},   {"colon", ":"},      {"comma", ","},      {"period", "."},
    {"dot", "."},         {"slash", "/"},       {"backslash", "\\"}, {"minus", "-"},
    {"hyphen", "-"},      {"equals", "="},      {"plus", "+"},       {"spacebar", "Space"},
    {"esc", "Escape"},    {"escape", "Escape"}, {"return", "Return"}, {"enter", "Return"},
    {"backspace", "Backspace"}, {"tab", "Tab"}, {"shift", "Left Shift"},
    {"lshift", "Left Shift"}, {"rshift", "Right Shift"}, {"ctrl", "Left Ctrl"},
    {"lctrl", "Left Ctrl"}, {"rctrl", "Right Ctrl"}, {"alt", "Left Alt"},
    {"lalt", "Left Alt"},  {"ralt", "Right Alt"},
};

std::string lowered(const std::string& text) {
  std::string out = text;
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

// How many characters have to change to turn `a` into `b`.
int edit_distance(const std::string& a, const std::string& b) {
  std::vector<int> previous(b.size() + 1);
  std::vector<int> current(b.size() + 1);
  for (std::size_t j = 0; j <= b.size(); ++j) previous[j] = static_cast<int>(j);
  for (std::size_t i = 1; i <= a.size(); ++i) {
    current[0] = static_cast<int>(i);
    for (std::size_t j = 1; j <= b.size(); ++j) {
      const int cost = a[i - 1] == b[j - 1] ? 0 : 1;
      current[j] = std::min({current[j - 1] + 1, previous[j] + 1, previous[j - 1] + cost});
    }
    previous = current;
  }
  return previous[b.size()];
}

}  // namespace

SDL_Scancode scancode_for_key_name(const std::string& name) {
  const SDL_Scancode direct = SDL_GetScancodeFromName(name.c_str());
  if (direct != SDL_SCANCODE_UNKNOWN) return direct;

  const std::string wanted = lowered(name);
  for (const Alias& alias : kAliases) {
    if (wanted != alias.alias) continue;
    const SDL_Scancode scancode = SDL_GetScancodeFromName(alias.name);
    if (scancode != SDL_SCANCODE_UNKNOWN) return scancode;
  }
  return SDL_SCANCODE_UNKNOWN;
}

std::string key_name_suggestions(const std::string& name) {
  const std::string wanted = lowered(name);
  // A name that is nearly right is worth pointing at.
  const int limit = std::max(2, static_cast<int>(wanted.size()) / 3);

  struct Candidate {
    std::string text;
    int distance;
  };
  std::vector<Candidate> candidates;
  for (int i = 0; i < SDL_SCANCODE_COUNT; ++i) {
    const char* candidate = SDL_GetScancodeName(static_cast<SDL_Scancode>(i));
    if (candidate == nullptr || candidate[0] == '\0') continue;
    const int distance = edit_distance(wanted, lowered(candidate));
    if (distance <= limit) candidates.push_back(Candidate{candidate, distance});
  }
  for (const Alias& alias : kAliases) {
    const int distance = edit_distance(wanted, alias.alias);
    if (distance <= limit) candidates.push_back(Candidate{alias.alias, distance});
  }

  std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
    if (a.distance != b.distance) return a.distance < b.distance;
    return a.text < b.text;
  });

  std::string found;
  int count = 0;
  for (const Candidate& candidate : candidates) {
    if (count > 0) found += ", ";
    found += candidate.text;
    if (++count == 5) break;
  }
  return found;
}

bool validate_keymap(const Keymap& keymap, std::string* error) {
  for (const Keymap::Binding& binding : keymap.bindings) {
    if (scancode_for_key_name(binding.key) != SDL_SCANCODE_UNKNOWN) continue;
    if (error != nullptr) {
      *error = "unknown key name: " + binding.key;
      const std::string suggestions = key_name_suggestions(binding.key);
      if (!suggestions.empty()) *error += " (did you mean " + suggestions + "?)";
    }
    return false;
  }
  if (error != nullptr) error->clear();
  return true;
}

}  // namespace harker::platform
