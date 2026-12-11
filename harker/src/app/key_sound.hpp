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
// It is the game's feedback, so what it plays is a rule and not a whim of the
// moment:
//
//  * Every press of a lane's key sounds. A press that lands on a note is
//    louder and gets a brighter layer on top; one that hits nothing is the
//    plain key sound, a little quieter.
//  * Each lane has its own pitch, a few cents apart, and the same key twice
//    in a row differs a little again: four keys do not sound like one key
//    four times, and a chord is heard as a chord.
//  * Keys pressed together are one chord. After the first, each further key
//    is quieter, so that a chord is thicker rather than louder.
//  * A key pressed again while its own sound is still ringing cuts that
//    sound short, in a few milliseconds: a fast run stays crisp instead of
//    piling up tails.
//  * A key that is already down cannot go down again: a second press without
//    a release in between is the switch bouncing, and is not heard.
//  * A hold that is carried to its end sounds once more, softly and higher,
//    when the key comes up.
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
  static constexpr float kEmptyGain = 0.55f;        // a press that hits nothing
  static constexpr float kChordGain = 0.70f;        // each key after the first of a chord
  static constexpr float kHitGain = 0.75f;          // the bright layer on a press that lands on a note
  static constexpr float kReleaseGain = 0.35f;      // a hold carried to its end
  static constexpr float kLaneCents = 60.0f;        // the outer lanes are this far from the middle
  static constexpr float kAlternateCents = 7.0f;    // the same key twice in a row differs by this much
  static constexpr float kReleaseCents = 300.0f;    // a release is higher than a press
  static constexpr float kCutSeconds = 0.004f;      // how fast a sound that is cut fades

  KeySound(int sample_rate, int channels, int lanes);

  // --- Before the stream starts ---
  // Mono float PCM at the device's sample rate. The caller keeps ownership;
  // the buffers must outlive the player and must not be modified afterwards.
  // The press sound is the key itself; the hit sound is the layer on top of
  // a press that lands on a note.
  void set_press_sample(const float* samples, std::size_t frames);
  void set_hit_sample(const float* samples, std::size_t frames);
  // Off: every press plays the press sound at full level, in the middle, with
  // nothing cut and no layer on top. It is what the keys sounded like before
  // the rules, kept for comparing the two by ear.
  void set_plain(bool plain);

  // --- Any thread ---
  // `master_gain` multiplies everything the song plays; `gain` is the volume
  // of the keys. Both are 0 to 1.
  void set_master_gain(float gain) noexcept {
    master_gain_.store(gain, std::memory_order_relaxed);
  }
  void set_gain(float gain) noexcept { sample_gain_.store(gain, std::memory_order_relaxed); }

  // --- The game thread ---
  // A key of `lane` went down at the song time `at`. `on_note` says whether
  // a note is there to be hit.
  void press(int lane, bool on_note, SongTime at) noexcept;
  // The key came up at `at`. `completed` says whether a hold was carried to
  // its end.
  void release(int lane, bool completed, SongTime at) noexcept;

  // --- The audio thread ---
  // Adds the keys into `out`, which already holds the music.
  void render(float* out, std::size_t frames) noexcept;

  struct Stats {
    std::uint32_t voices_started = 0;
    std::uint32_t voices_dropped = 0;
    std::uint32_t voices = 0;
  };
  Stats stats() const noexcept;

 private:
  enum class Kind : std::uint8_t { Press, Hit, Release };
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
  const float* hit_ = nullptr;
  std::size_t hit_frames_ = 0;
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
