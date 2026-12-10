#pragma once

#include <cstdint>

#include "core/time.hpp"

namespace harker {

// One observation of the audio output: at host time `host_ns`, `frames` frames
// of the song stream had reached the listener. `host_ns` shares the monotonic
// clock domain of the input event timestamps.
struct ClockSample {
  std::int64_t frames = 0;
  std::int64_t host_ns = 0;
  std::int64_t rate = 0;  // frames per second
};

struct ClockStats {
  std::uint32_t samples = 0;
  std::uint32_t snaps = 0;      // samples that disagreed with the clock by more than the threshold
  SongTime last_error = 0;      // disagreement of the latest sample, microseconds
};

// Maps host time to song time from the audio backend's clock samples.
//
// The backend reports a position and the time that position corresponds to. The
// clock fits a line through those reports and follows it between them, so the
// song time never moves backwards and does not stutter when a report arrives
// late. A report that disagrees by more than kSnapThreshold (a pause, a seek,
// an underrun) replaces the line instead.
class SongClock {
 public:
  static constexpr SongTime kSnapThreshold = millis(50);
  // Never run further ahead of the last report than this; if the audio thread
  // stops reporting, song time freezes.
  static constexpr SongTime kMaxLead = millis(100);
  static constexpr std::int64_t kBlend = 8;

  // `output_offset` is how much later the sound is heard than the backend
  // reports it (device latency that the backend does not know about).
  explicit SongClock(SongTime output_offset = 0) : output_offset_(output_offset) {}

  void update(const ClockSample& sample);

  // Song time at `host_ns`, which may lie in the past (an input's timestamp).
  SongTime at(std::int64_t host_ns) const;
  // Song time right now. Never returns less than a previous call.
  SongTime now(std::int64_t host_ns);
  // Host time at which `song_time` is heard. Undefined until locked().
  std::int64_t host_time_for(SongTime song_time) const;

  bool locked() const { return locked_; }
  std::int64_t rate() const { return rate_; }
  const ClockStats& stats() const { return stats_; }

 private:
  SongTime output_offset_;
  bool locked_ = false;
  std::int64_t rate_ = 0;
  std::int64_t offset_us_ = 0;        // song position at host time zero
  SongTime sample_pos_ = 0;           // position of the latest sample
  std::int64_t sample_host_ns_ = 0;   // host time of the latest sample
  std::int64_t sample_frames_ = 0;    // raw frames of the latest sample, to ignore repeats
  SongTime last_now_ = 0;
  ClockStats stats_;
};

}  // namespace harker
