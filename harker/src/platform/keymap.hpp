#pragma once

#include <string>
#include <vector>

namespace harker::platform {

// Which physical keys drive which virtual lane.
//
// The game has a fixed set of virtual lanes and every chart is mapped onto
// them. A keymap says which physical keys press which lane. Several keys may
// drive the same lane, so a player can use eight keys for four lanes, or put
// every lane under one hand.
//
// The key names are the platform's own: SDL calls the D key "D" and the left
// shift "Left Shift". Another platform has to spell its keys the same way so
// that one configuration file works everywhere.
struct Keymap {
  struct Binding {
    std::string key;  // the platform's name for the key
    int lane = 0;     // the virtual lane it presses
  };

  std::vector<Binding> bindings;

  // The keys bound to `lane`, in the order they were bound.
  std::vector<std::string> keys_for(int lane) const;
};

// The label to draw under a lane: the first key bound to it, and how many
// other keys share the lane.
std::string keymap_label(const Keymap& keymap, int lane);

// Checks that the platform knows every key name in the keymap.
//
// The names are the platform's own, so only the platform can tell whether
// "Left Shift" is a key it has. Each platform provides its own answer.
bool validate_keymap(const Keymap& keymap, std::string* error);

}  // namespace harker::platform
