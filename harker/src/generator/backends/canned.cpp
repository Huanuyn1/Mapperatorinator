#include "generator/backends/canned.hpp"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <utility>

namespace harker::generator {
namespace {

bool read_file(const std::string& path, std::string* out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  out->assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return true;
}

// FNV-1a, 64 bit. A cheap content hash for the cache key; not a security hash.
std::string content_hash(const std::string& bytes) {
  std::uint64_t hash = 14695981039346656037ull;
  for (const unsigned char c : bytes) {
    hash ^= c;
    hash *= 1099511628211ull;
  }
  char text[17];
  std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(hash));
  return text;
}

class CannedGenerator final : public ChartGenerator {
 public:
  explicit CannedGenerator(std::string path) : path_(std::move(path)) {}

  const char* name() const override { return "canned"; }

  std::string fingerprint() const override {
    std::string text;
    if (!read_file(path_, &text)) return "canned:" + path_ + ":unreadable";
    return "canned:" + path_ + ":" + content_hash(text);
  }

  bool generate(const Request& request, const Watch& watch, Result* result) override {
    // The canned chart was made for some other song; it is not this request's.
    (void)request;
    if (watch.cancel != nullptr && watch.cancel->load()) {
      result->error = "cancelled";
      return false;
    }
    std::string text;
    if (!read_file(path_, &text)) {
      result->error = "cannot read " + path_;
      return false;
    }
    if (text.empty()) {
      result->error = path_ + " is empty";
      return false;
    }
    if (watch.progress) watch.progress(1.0, "read " + path_);
    result->osu = std::move(text);
    return true;
  }

 private:
  std::string path_;
};

}  // namespace

std::unique_ptr<ChartGenerator> make_canned_generator(const Settings& settings,
                                                      std::string* error) {
  if (settings.model.empty()) {
    if (error != nullptr) {
      *error = "the canned generator needs [generator] model to name an .osu file";
    }
    return nullptr;
  }
  std::string text;
  if (!read_file(settings.model, &text)) {
    if (error != nullptr) {
      *error = "the canned generator cannot read [generator] model " + settings.model;
    }
    return nullptr;
  }
  return std::make_unique<CannedGenerator>(settings.model);
}

}  // namespace harker::generator
