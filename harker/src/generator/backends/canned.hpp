#pragma once

#include <memory>
#include <string>

#include "generator/generator.hpp"

namespace harker::generator {

// The reference backend: it returns the text of the .osu file that
// Settings::model names. It makes no chart, it repeats one, which is what
// makes it useful for trying the whole path without a model and for showing
// what a backend has to do.
std::unique_ptr<ChartGenerator> make_canned_generator(const Settings& settings,
                                                      std::string* error);

}  // namespace harker::generator
