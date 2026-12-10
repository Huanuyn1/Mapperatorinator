#pragma once

#include <SDL3/SDL.h>

#include <string>

namespace harker::platform {

// The SDL scancode for a key name, or SDL_SCANCODE_UNKNOWN when this
// platform has no such key.
//
// Names are matched without regard to case, so "d" and "D" are the same key.
// The punctuation keys are named after the symbol they produce, which is not
// what a person would write in a configuration file, so the usual words for
// them are accepted as well.
SDL_Scancode scancode_for_key_name(const std::string& name);

// The key names that could have been meant instead of `name`.
std::string key_name_suggestions(const std::string& name);

}  // namespace harker::platform
