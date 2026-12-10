#include "platform/host_time.hpp"

#include <time.h>

#include <cstdint>

namespace harker::platform {

// The platform's own monotonic clock: CLOCK_MONOTONIC.
//
// This is the clock the audio servers of this platform report their
// timestamps in: ALSA's SND_PCM_TSTAMP_TYPE_MONOTONIC and PipeWire's stream
// time both count CLOCK_MONOTONIC.
std::int64_t native_now_ns() {
  struct timespec ts {};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<std::int64_t>(ts.tv_sec) * 1'000'000'000 + ts.tv_nsec;
}

}  // namespace harker::platform
