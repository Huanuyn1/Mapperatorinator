#pragma once

#include <string>
#include <vector>

#include "app/chart_source.hpp"
#include "app/config.hpp"

namespace harker::app {

// A run out of an osu! package: the chart in it, mapped onto the game's four
// lanes, and its audio decoded. Nothing here touches the window, so it runs
// on whatever thread calls it.
bool load_package(const Config& config, const std::string& osz_path, ChartSource* out,
                  std::vector<float>* music, std::string* error);

}  // namespace harker::app
