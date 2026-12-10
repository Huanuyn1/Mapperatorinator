#include "platform/host_time.hpp"

#include <mach/mach_time.h>

#include <cstdint>

namespace harker::platform {
namespace {

// mach_absolute_time counts in units that are not nanoseconds. The ratio is
// fixed for the life of the machine.
struct Timebase {
  std::uint64_t numer = 1;
  std::uint64_t denom = 1;
};

Timebase timebase() {
  static const Timebase base = [] {
    mach_timebase_info_data_t info{};
    mach_timebase_info(&info);
    return Timebase{info.numer, info.denom};
  }();
  return base;
}

}  // namespace

// The platform's own monotonic clock: mach_absolute_time.
//
// This is the clock the audio backends of this platform report their
// timestamps in: Core Audio's host time counts the same counter.
std::int64_t native_now_ns() {
  const Timebase base = timebase();
  const std::int64_t ticks = static_cast<std::int64_t>(mach_absolute_time());

  // Ticks times the numerator overflows on a machine that has been up for
  // years, so the quotient and the remainder are converted separately.
  return (ticks / static_cast<std::int64_t>(base.denom)) * static_cast<std::int64_t>(base.numer) +
         (ticks % static_cast<std::int64_t>(base.denom)) * static_cast<std::int64_t>(base.numer) /
             static_cast<std::int64_t>(base.denom);
}

}  // namespace harker::platform
