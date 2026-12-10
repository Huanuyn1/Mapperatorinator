#include "core/song_clock.hpp"

#include <algorithm>

namespace harker {
namespace {

// Rounded division, also correct for negative values.
std::int64_t div_round(std::int64_t value, std::int64_t divisor) {
  return value >= 0 ? (value + divisor / 2) / divisor : (value - divisor / 2) / divisor;
}

SongTime frames_to_us(std::int64_t frames, std::int64_t rate) {
  if (rate <= 0 || frames <= 0) return 0;
  return static_cast<SongTime>(frames * kMicrosPerSecond / rate);
}

}  // namespace

void SongClock::update(const ClockSample& sample) {
  if (sample.rate <= 0 || sample.host_ns <= 0) return;
  // The game loop usually reads the same sample on several frames; only a new
  // observation should move the clock.
  if (sample.frames == sample_frames_ && sample.host_ns == sample_host_ns_ &&
      sample.rate == rate_) {
    return;
  }
  sample_frames_ = sample.frames;

  const SongTime pos = frames_to_us(sample.frames, sample.rate) - output_offset_;
  // Where this sample puts the song at host time zero.
  const std::int64_t implied = pos - div_round(sample.host_ns, kNanosPerMicro);

  if (!locked_) {
    locked_ = true;
    offset_us_ = implied;
  } else {
    const std::int64_t error = implied - offset_us_;
    if (error > kSnapThreshold || error < -kSnapThreshold) {
      offset_us_ = implied;
      ++stats_.snaps;
    } else {
      offset_us_ += error / kBlend;
    }
    stats_.last_error = error;
  }

  rate_ = sample.rate;
  sample_pos_ = pos;
  sample_host_ns_ = sample.host_ns;
  ++stats_.samples;
}

SongTime SongClock::at(std::int64_t host_ns) const {
  if (!locked_) return 0;
  SongTime t = offset_us_ + div_round(host_ns, kNanosPerMicro);
  if (host_ns >= sample_host_ns_) t = std::min(t, sample_pos_ + kMaxLead);
  return std::max<SongTime>(t, 0);
}

SongTime SongClock::now(std::int64_t host_ns) {
  const SongTime t = at(host_ns);
  last_now_ = std::max(last_now_, t);
  return last_now_;
}

std::int64_t SongClock::host_time_for(SongTime song_time) const {
  return (song_time - offset_us_) * kNanosPerMicro;
}

}  // namespace harker
