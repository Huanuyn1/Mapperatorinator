#pragma once

#include <cstdint>

namespace harker::platform {

// The host clock: monotonic nanoseconds, in the domain of SDL's tick counter.
//
// Input event timestamps and audio clock samples are both expressed in this
// domain, so they can be compared with each other. SDL counts from the moment
// the program started, so this is a monotonic clock that means the same thing
// on every platform SDL runs on.
//
// The host clock is *not* the platform's own monotonic clock. On Linux SDL
// counts CLOCK_MONOTONIC_RAW while the audio servers count CLOCK_MONOTONIC,
// and the two drift apart when NTP adjusts the clock. Use
// host_from_native_clock() to bring a native timestamp into this domain.
std::int64_t host_now_ns();

// The platform's own monotonic clock, in nanoseconds. This is the clock the
// audio backends of this platform report their timestamps in.
//
// Each platform provides its own: CLOCK_MONOTONIC on Linux, the performance
// counter on Windows, mach_absolute_time on macOS.
std::int64_t native_now_ns();

// Converts a reading of the platform's own monotonic clock into the host
// domain. A reading that is not close to the current host time (a different
// clock, or a stale timestamp) is replaced by the current host time.
std::int64_t host_from_native_clock(std::int64_t native_ns);

}  // namespace harker::platform
