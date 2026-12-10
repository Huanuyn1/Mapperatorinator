#include "platform/host_time.hpp"

#include <windows.h>

#include <cstdint>

namespace harker::platform {
namespace {

// The performance counter runs at a rate Windows picks at boot. It is read
// once and kept: the rate does not change while the machine is up.
std::int64_t counter_frequency() {
  static const std::int64_t frequency = [] {
    LARGE_INTEGER value{};
    QueryPerformanceFrequency(&value);
    return static_cast<std::int64_t>(value.QuadPart);
  }();
  return frequency;
}

}  // namespace

// The platform's own monotonic clock: the performance counter.
//
// This is the clock the audio backends of this platform report their
// timestamps in: WASAPI's IAudioClock counts the same counter.
std::int64_t native_now_ns() {
  LARGE_INTEGER counter{};
  QueryPerformanceCounter(&counter);
  const std::int64_t ticks = static_cast<std::int64_t>(counter.QuadPart);
  const std::int64_t frequency = counter_frequency();

  // Ticks times a billion overflows after a quarter of an hour of machine
  // uptime, so the seconds and the remainder are converted separately.
  return (ticks / frequency) * 1'000'000'000 + (ticks % frequency) * 1'000'000'000 / frequency;
}

}  // namespace harker::platform
