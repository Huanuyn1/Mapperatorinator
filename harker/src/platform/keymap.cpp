#include "platform/keymap.hpp"

namespace harker::platform {

std::vector<std::string> Keymap::keys_for(int lane) const {
  std::vector<std::string> names;
  for (const Binding& binding : bindings) {
    if (binding.lane == lane) names.push_back(binding.key);
  }
  return names;
}

std::string keymap_label(const Keymap& keymap, int lane) {
  const std::vector<std::string> names = keymap.keys_for(lane);
  if (names.empty()) return "";
  if (names.size() == 1) return names[0];
  return names.front() + "+" + std::to_string(names.size() - 1);
}

}  // namespace harker::platform
