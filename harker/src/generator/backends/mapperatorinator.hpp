#pragma once

#include <memory>
#include <string>

#include "generator/generator.hpp"

namespace harker::generator {

// The Mapperatorinator backend: it runs the model as a child process.
//
// The model is a Python command-line tool with no API of its own, so it can
// only be used where a process can be started: the desktop. It is given the
// audio, an empty directory to write into, and `export_osz=true`, and it
// leaves one `.osz` package there; the path of that package comes back in
// Result::osz_path. What it prints while it works is read as it comes, so
// that the progress bar it draws is the progress of the call.
//
// Settings: `command` is the program to run (the interpreter, or a wrapper
// that starts it in the model's environment; `python` when empty), `script`
// the inference.py to run, `model` the trained model, `lora` its LoRA
// weights. `timeout_s` is how long the call may take.
std::unique_ptr<ChartGenerator> make_mapperatorinator_generator(const Settings& settings,
                                                                std::string* error);

}  // namespace harker::generator
