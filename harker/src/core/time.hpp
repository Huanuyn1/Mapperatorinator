#pragma once

#include <cstdint>

namespace harker {

// Song time is an integer count of microseconds on the song timeline. Every
// judgement is made in these units, so results never depend on floating point.
using SongTime = std::int64_t;

inline constexpr SongTime kMicrosPerMilli = 1'000;
inline constexpr SongTime kMicrosPerSecond = 1'000'000;
inline constexpr std::int64_t kNanosPerMicro = 1'000;
inline constexpr std::int64_t kNanosPerSecond = 1'000'000'000;

constexpr SongTime millis(int milliseconds) { return milliseconds * kMicrosPerMilli; }

}  // namespace harker
