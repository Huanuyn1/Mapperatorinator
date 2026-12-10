#include "app/theme.hpp"

namespace harker::app {

const Theme& default_theme() {
  static const Theme theme;
  return theme;
}

}  // namespace harker::app
