#include "platform/host_time.hpp"

#include <SDL3/SDL.h>

#include <atomic>
#include <cstdint>

namespace harker::platform {
namespace {

// The offset between the host clock and the platform's own clock.
//
// The two are two readings of the same passage of time, so one is the other
// plus a constant. The constant is measured rather than assumed, because the
// two are not the same source everywhere: on Linux SDL counts
// CLOCK_MONOTONIC_RAW and the audio servers count CLOCK_MONOTONIC, which NTP
// adjusts.
//
// The offset is measured once and then reused. Measuring it on every call
// would put two extra clock reads on the audio thread's path, and the
// measurement itself jitters. NTP adjusts the platform clock slowly, so the
// offset drifts a little; it is measured again every kResyncInterval.
constexpr std::int64_t kResyncIntervalNs = 10'000'000'000;

// A device timestamp that is further than this from the current host time
// either came from another clock or is too old to be a "now".
constexpr std::int64_t kMaxSkewNs = 1'000'000'000;

std::atomic<std::int64_t> g_offset_ns{0};
std::atomic<std::int64_t> g_measured_at_ns{0};
std::atomic<bool> g_have_offset{false};
std::atomic_flag g_measuring = ATOMIC_FLAG_INIT;

// host = native + offset at this instant. The two native readings bracket the
// host reading, so the measurement is not skewed by the time it took.
std::int64_t measure_offset() {
  const std::int64_t before = native_now_ns();
  const std::int64_t host = host_now_ns();
  const std::int64_t after = native_now_ns();
  const std::int64_t native_mid = before + (after - before) / 2;
  return host - native_mid;
}

void ensure_offset(std::int64_t host) {
  if (!g_have_offset.load(std::memory_order_acquire)) {
    // The first call measures the offset. Two threads may do this at the same
    // time; the two measurements are within a nanosecond of each other.
    const std::int64_t offset = measure_offset();
    g_offset_ns.store(offset, std::memory_order_release);
    g_measured_at_ns.store(host, std::memory_order_release);
    g_have_offset.store(true, std::memory_order_release);
    return;
  }

  const std::int64_t measured = g_measured_at_ns.load(std::memory_order_relaxed);
  if (host - measured < kResyncIntervalNs) return;

  // Measuring again is rare and not on anyone's critical path. One thread
  // does it; the others carry on with the value they have.
  if (g_measuring.test_and_set(std::memory_order_acquire)) return;
  const std::int64_t offset = measure_offset();
  g_offset_ns.store(offset, std::memory_order_release);
  g_measured_at_ns.store(host, std::memory_order_release);
  g_measuring.clear(std::memory_order_release);
}

}  // namespace

std::int64_t host_now_ns() { return static_cast<std::int64_t>(SDL_GetTicksNS()); }

std::int64_t host_from_native_clock(std::int64_t native_ns) {
  const std::int64_t host = host_now_ns();
  ensure_offset(host);

  const std::int64_t converted = native_ns + g_offset_ns.load(std::memory_order_acquire);
  if (converted - host > kMaxSkewNs || host - converted > kMaxSkewNs) {
    // Another clock, or a timestamp too old to mean "now".
    return host;
  }
  return converted;
}

}  // namespace harker::platform
