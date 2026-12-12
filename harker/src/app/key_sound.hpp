// The sound of the keys while a song plays.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "core/chart.hpp"
#include "core/ring_buffer.hpp"
#include "core/time.hpp"

namespace harker::app {

// What the keys sound like, and when.
//
// It is the sound of the operation, the way the tap sound of BanG Dream!
// Girls Band Party! is an SE of the tap itself: it plays when a key goes
// down, at the same level whether or not a note was there, and its timing
// has nothing to do with the judgement. The rules that are left keep that
// sound clean:
//
//  * Every press of a lane's key sounds.
//  * Each lane sits a little to its own side and has its own pitch, a few
//    cents apart, so that four keys are not one key four times.
//  * Keys pressed together are one chord: after the first, each further key
//    is quieter, so that a chord is thicker rather than louder.
//  * A key pressed again while its own sound is still ringing cuts that
//    sound short, in a few milliseconds.
//  * A key that is already down cannot go down again: a second press without
//    a release in between is the switch bouncing, and is not heard.
//  * A hold that is carried to its end sounds a second, brighter sound when
//    the key comes up; let go early, and nothing sounds.
//
// The keys are mixed to be heard over the music: they are louder than their
// files, and a soft limiter keeps a chord, and the music under it, from
// clipping.
//
// The rules are worked out on the game thread, when the key is pressed. The
// audio thread is handed the result through a lock-free ring; it mixes what
// it is given and never allocates, locks or blocks.
class KeySound {
 public:
  static constexpr std::size_t kMaxVoices = 16;

  // The rules, as numbers.
  static constexpr SongTime kChordWindow = 15'000;  // keys this close together are one chord
  static constexpr SongTime kChordSpan = 45'000;    // and a chord is at most this long
  static constexpr float kChordGain = 0.60f;        // each key after the first of a chord
  static constexpr float kEndGain = 0.80f;          // a hold carried to its end
  static constexpr float kLaneCents = 35.0f;        // the outer lanes are this far from the middle
  static constexpr float kAlternateCents = 6.0f;    // the same key twice in a row differs by this much
  static constexpr float kCutSeconds = 0.004f;      // how fast a sound that is cut fades
  // How much louder than its file the key sound is mixed. The file peaks at
  // 0.9; at the default volumes one key comes out at three quarters of full
  // scale, and at full key volume the limiter keeps it just under full scale.
  // That is the point: it has to be heard over the music.
  static constexpr float kMakeup = 1.5f;
  // The limiter leaves a sum below this alone and bends anything above it
  // towards 1. It sits high enough that one key is not touched at the
  // default volumes, and only chords and keys over loud music are.
  static constexpr float kKnee = 0.9f;

  KeySound(int sample_rate, int channels, int lanes);

  // --- Before the stream starts ---
  // Mono float PCM at the device's sample rate. The caller keeps ownership;
  // the buffers must outlive the player and must not be modified afterwards.
  // The press sound is the key itself; the end sound is what a hold sounds
  // when it is carried to its end.
  void set_press_sample(const float* samples, std::size_t frames);
  void set_end_sample(const float* samples, std::size_t frames);
  // Off: every press plays the press sound as it is in its file, with the
  // lane's own pan but not its own pitch, with nothing cut, no end sound and
  // no boost. It is what the keys sounded like before the rules, kept for
  // comparing the two by ear.
  void set_plain(bool plain);

  // --- Any thread ---
  // `master_gain` multiplies everything the song plays; `gain` is the volume
  // of the keys. Both are 0 to 1.
  void set_master_gain(float gain) noexcept {
    master_gain_.store(gain, std::memory_order_relaxed);
  }
  void set_gain(float gain) noexcept { sample_gain_.store(gain, std::memory_order_relaxed); }

  // --- The game thread ---
  // A key of `lane` went down at the song time `at`.
  void press(int lane, SongTime at) noexcept;
  // The key came up at `at`. `completed` says whether a hold was carried to
  // its end.
  void release(int lane, bool completed, SongTime at) noexcept;

  // --- The audio thread ---
  // Adds the keys into `out`, which already holds the music.
  void render(float* out, std::size_t frames) noexcept;
  // Runs `count` samples through the limiter: what the keys' own sum goes
  // through, and what the finished mix of music and keys goes through, so
  // that a key over a loud passage bends instead of clipping at the device.
  static void limit(float* samples, std::size_t count) noexcept;

  struct Stats {
    std::uint32_t voices_started = 0;
    std::uint32_t voices_dropped = 0;
    std::uint32_t voices = 0;
  };
  Stats stats() const noexcept;

 private:
  enum class Kind : std::uint8_t { Press, End };
  struct Trigger {
    std::int8_t lane = -1;
    Kind kind = Kind::Press;
    float gain = 1.0f;
    float cents = 0.0f;
  };
  struct Voice {
    const float* data = nullptr;
    std::size_t frames = 0;
    float pos = 0.0f;    // where it is in the sample, in frames
    float rate = 1.0f;   // how fast it is played: 2 to the power of cents / 1200
    float left = 0.0f;
    float right = 0.0f;
    float fade = 0.0f;   // above 0 while it is being cut: the share of itself it still has
    std::int8_t lane = -1;
    bool active = false;
  };

  float lane_cents(int lane) const;
  void push(const Trigger& trigger) noexcept;

  int sample_rate_;
  int channels_;
  int lanes_;
  float fade_step_ = 0.0f;

  const float* press_ = nullptr;
  std::size_t press_frames_ = 0;
  const float* end_ = nullptr;
  std::size_t end_frames_ = 0;
  bool plain_ = false;

  // What the rules remember. Only the game thread touches these.
  std::array<bool, kGameLanes> down_{};
  std::array<bool, kGameLanes> alternate_{};
  SongTime last_press_at_ = 0;
  SongTime chord_first_ = 0;
  int chord_keys_ = 0;

  SpscRing<Trigger, 64> triggers_;
  std::array<Voice, kMaxVoices> voices_{};  // the audio thread only
  std::atomic<float> master_gain_{1.0f};
  std::atomic<float> sample_gain_{1.0f};
  std::atomic<std::uint32_t> started_{0};
  std::atomic<std::uint32_t> dropped_{0};
  std::atomic<std::uint32_t> active_{0};
};

}  // namespace harker::app
