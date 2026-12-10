#pragma once

#include "generator/generator.hpp"

// Each backend lives in its own translation unit and is compiled in only when
// the build found what it needs (the HARKER_GENERATOR_* defines come from
// cmake/GeneratorBackends.cmake). Adding a backend means adding a factory
// here, a source file in backends/, a row in generator.cpp and a branch in
// harker_add_generator_backends(); nothing else in the tree changes.

namespace harker::generator {

// The reference backend: returns the text of the .osu file that
// Settings::model names. It needs nothing, so it is always built, but "auto"
// never picks it: it makes no chart, it repeats one.
std::unique_ptr<ChartGenerator> make_canned_generator(const Settings& settings,
                                                      std::string* error);

// The Mapperatorinator backend: runs the model as a child process. It needs
// nothing to build, so it is always compiled in, but it can only be set up
// where `model` and `script` name a model that is installed.
std::unique_ptr<ChartGenerator> make_mapperatorinator_generator(const Settings& settings,
                                                                std::string* error);

}  // namespace harker::generator
