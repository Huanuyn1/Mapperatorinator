#include "generator/generator.hpp"

#include "generator/generator_backends.hpp"

namespace harker::generator {
namespace {

struct Backend {
  const char* name;
  std::unique_ptr<ChartGenerator> (*make)(const Settings&, std::string*);
  bool auto_select;
};

const Backend kBackends[] = {
    {"mapperatorinator", &make_mapperatorinator_generator, true},
    {"canned", &make_canned_generator, false},
};

std::string known_names() {
  std::string names;
  for (const Backend& backend : kBackends) {
    if (!names.empty()) names += ", ";
    names += backend.name;
  }
  return names;
}

}  // namespace

std::vector<std::string> available_generators() {
  std::vector<std::string> names;
  for (const Backend& backend : kBackends) {
    if (backend.auto_select) names.emplace_back(backend.name);
  }
  return names;
}

std::unique_ptr<ChartGenerator> make_generator(const Settings& settings, std::string* error) {
  const auto fail = [error](std::string why) {
    if (error != nullptr) *error = std::move(why);
    return std::unique_ptr<ChartGenerator>();
  };

  if (settings.backend == "off") {
    return fail("the chart generator is switched off ([generator] backend off)");
  }

  if (settings.backend == "auto") {
    // The first one that can be set up wins. A backend that cannot be set up
    // says why, and that is the answer when nothing else is left to try.
    std::string tried;
    for (const Backend& backend : kBackends) {
      if (!backend.auto_select) continue;
      std::string why;
      std::unique_ptr<ChartGenerator> generator = backend.make(settings, &why);
      if (generator != nullptr) return generator;
      if (!tried.empty()) tried += "; ";
      tried += why;
    }
    if (tried.empty()) {
      const std::string known = known_names();
      if (known.empty()) return fail("this build has no chart generator");
      return fail("no chart generator is selected automatically; name one in [generator] "
                  "backend (have: " + known + ")");
    }
    return fail(tried);
  }

  for (const Backend& backend : kBackends) {
    if (settings.backend != backend.name) continue;
    return backend.make(settings, error);
  }
  return fail("no chart generator '" + settings.backend + "' in this build (have: " +
              known_names() + ")");
}

}  // namespace harker::generator
