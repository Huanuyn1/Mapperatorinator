#include "core/session.hpp"

#include <algorithm>

namespace harker {

void Session::advance(SongTime now) {
  std::stable_sort(pending_.begin(), pending_.end(),
                   [](const InputRecord& a, const InputRecord& b) { return a.time < b.time; });
  std::size_t applied = 0;
  while (applied < pending_.size() && pending_[applied].time <= now) {
    const InputRecord& r = pending_[applied];
    judge_.input(r.lane, r.down, r.time);
    ++applied;
  }
  pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(applied));
  judge_.update(now);
}

}  // namespace harker
