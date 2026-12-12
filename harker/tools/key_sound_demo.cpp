// Renders what the keys sound like, without a song: a few short WAV files to
// listen to. Each is rendered twice, with the rules and without them, so the
// two can be compared by ear. With a music file, each is also rendered over
// that music at the default volumes, which is the only way to hear whether
// the keys are loud enough.
//
//   key_sound_demo OUTDIR [ASSETS_DIR [MUSIC.wav]]
//
// ASSETS_DIR is where key-press.wav and key-end.wav are (default: assets/y2k).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "app/audio_assets.hpp"
#include "app/game/melody.hpp"
#include "app/game/spectrum.hpp"
#include "app/key_sound.hpp"
#include "platform/audio_decode.hpp"

using namespace harker;
using namespace harker::app;

namespace {

constexpr int kRate = 48000;
constexpr int kChannels = 2;
constexpr std::size_t kBlock = 64;

// The volumes the game starts with (config.hpp): master 80, keys 70.
constexpr float kMaster = 0.8f;
constexpr float kKeyVolume = 0.7f;

// Where the music of the file starts in the rendered file: the first key is
// at 0.2 s, and the music begins with it.
constexpr double kMusicStart = 0.2;

// How long the piece of music a key plays is: the same as the key's own
// sound, so that the two feel the same length.
constexpr std::size_t kSamplerFrames = 4320;  // 90 ms

// Something a key does, `at` seconds into the file.
struct Event {
  double at;
  int lane;
  bool down;
  bool completed;
};

struct Scenario {
  const char* name;
  double seconds;
  std::vector<Event> events;
};

// 16-bit PCM, stereo.
bool write_wav(const std::string& path, const std::vector<float>& samples) {
  std::FILE* file = std::fopen(path.c_str(), "wb");
  if (file == nullptr) return false;
  const std::uint32_t data_bytes = static_cast<std::uint32_t>(samples.size() * sizeof(std::int16_t));
  const std::uint32_t rate = kRate;
  const std::uint32_t byte_rate = kRate * kChannels * 2;
  const std::uint16_t channels = kChannels;
  const std::uint16_t block = kChannels * 2;
  const std::uint16_t bits = 16;
  const std::uint32_t riff = 36 + data_bytes;
  const std::uint32_t fmt = 16;
  const std::uint16_t pcm = 1;
  std::fwrite("RIFF", 1, 4, file);
  std::fwrite(&riff, 4, 1, file);
  std::fwrite("WAVEfmt ", 1, 8, file);
  std::fwrite(&fmt, 4, 1, file);
  std::fwrite(&pcm, 2, 1, file);
  std::fwrite(&channels, 2, 1, file);
  std::fwrite(&rate, 4, 1, file);
  std::fwrite(&byte_rate, 4, 1, file);
  std::fwrite(&block, 2, 1, file);
  std::fwrite(&bits, 2, 1, file);
  std::fwrite("data", 1, 4, file);
  std::fwrite(&data_bytes, 4, 1, file);
  for (const float sample : samples) {
    const std::int16_t value =
        static_cast<std::int16_t>(std::lround(std::clamp(sample, -1.0f, 1.0f) * 32767.0f));
    std::fwrite(&value, 2, 1, file);
  }
  std::fclose(file);
  return true;
}

// Plays `events` over `seconds` the way the game does: the game thread acts,
// then the audio thread renders a block. With `music`, the keys play over it
// at the default volumes and the sum goes through the limiter, as in the
// game; the key also follows the melody of that music, as it does in the
// game.
std::vector<float> render(const std::vector<Event>& events, double seconds, bool plain,
                          const std::vector<float>& press, const std::vector<float>& end,
                          const std::vector<float>& bright, const std::vector<float>* music) {
  KeySound keys(kRate, kChannels, kGameLanes);
  keys.set_press_sample(press.data(), press.size());
  keys.set_end_sample(end.data(), end.size());
  if (!bright.empty()) keys.set_bright_sample(bright.data(), bright.size());
  keys.set_plain(plain);
  const std::size_t frames = static_cast<std::size_t>(seconds * kRate);
  std::vector<float> out(frames * kChannels, 0.0f);
  const bool over_music = music != nullptr && !music->empty();
  if (over_music) {
    keys.set_master_gain(kMaster);
    keys.set_gain(kKeyVolume);
    // The music starts with the first key, like a song that begins on its
    // first note. The game's mixer plays it in the middle, at the master
    // volume; the keys of the demo alone are at full volume.
    const std::size_t start = static_cast<std::size_t>(0.2 * kRate);
    for (std::size_t i = 0; i < frames; ++i) {
      const std::size_t at = start + i;
      const float s = at < music->size() ? (*music)[at] * kMaster : 0.0f;
      out[i * kChannels] = s;
      out[i * kChannels + 1] = s;
    }
  }
  game::Spectrum spectrum;
  game::Melody melody;
  std::size_t next = 0;
  for (std::size_t frame = 0; frame < frames; frame += kBlock) {
    // What the music is doing at this moment, as the picture works it out.
    // The music of the file starts at `kMusicStart`, so the song's time is
    // that much behind the file's.
    const double song_time = static_cast<double>(frame) / kRate - kMusicStart;
    const SongTime song_now = static_cast<SongTime>(song_time * 1e6);
    spectrum.update(music != nullptr ? music->data() : nullptr, music != nullptr ? music->size() : 0,
                    kRate, song_now, static_cast<float>(kBlock) / kRate);
    melody.update(spectrum);
    const double until = static_cast<double>(frame + kBlock) / kRate;
    while (next < events.size() && events[next].at < until) {
      const Event& e = events[next++];
      const SongTime at = static_cast<SongTime>(e.at * 1e6);
      if (e.down) {
        // The key plays the music: a piece of it from this moment on. The
        // music of the file starts at `kMusicStart`, so the song's time is
        // that much behind the file's.
        const SongTime song_now = static_cast<SongTime>((e.at - kMusicStart) * 1e6);
        const KeySound::Sample sample =
            KeySound::sample_at(music != nullptr ? music->data() : nullptr,
                                music != nullptr ? music->size() : 0, kRate, song_now, kSamplerFrames);
        keys.press(e.lane, at, melody.tone(), sample);
      } else {
        keys.release(e.lane, e.completed, at, melody.tone());
      }
    }
    keys.render(out.data() + frame * kChannels, std::min(kBlock, frames - frame));
  }
  if (over_music) KeySound::limit(out.data(), out.size());
  return out;
}

// A press, and the release that follows it `held` seconds later. A key that
// is never let go of cannot go down again, so every press here is a pair.
void tap(std::vector<Event>& events, double at, int lane, double held = 0.06) {
  events.push_back({at, lane, true, false});
  events.push_back({at + held, lane, false, false});
}

std::vector<Scenario> scenarios() {
  std::vector<Scenario> list;
  // One key at a time, every half second, left to right: the pitch of each lane.
  {
    Scenario single{"single", 2.6, {}};
    for (int i = 0; i < 4; ++i) tap(single.events, 0.2 + 0.5 * i, i);
    list.push_back(single);
  }
  // Chords: two keys, then three, then four. The keys of a chord land within
  // a frame of each other, a millisecond apart here.
  {
    Scenario chord{"chord", 3.2, {}};
    tap(chord.events, 0.2, 0);
    tap(chord.events, 0.201, 3);
    for (int i = 0; i < 3; ++i) tap(chord.events, 1.2 + 0.001 * i, i);
    for (int i = 0; i < 4; ++i) tap(chord.events, 2.2 + 0.001 * i, i);
    list.push_back(chord);
  }
  // A run faster than the sound is long: thirty-second notes at 160 BPM, 47 ms
  // apart, on one key and then alternating two keys. Each press comes while
  // the key's own sound is still ringing.
  {
    Scenario run{"run", 3.4, {}};
    const double step = 60.0 / 160.0 / 8.0;
    for (int i = 0; i < 24; ++i) tap(run.events, 0.2 + i * step, 1, 0.03);
    for (int i = 0; i < 24; ++i) tap(run.events, 1.7 + i * step, i % 2 == 0 ? 1 : 2, 0.03);
    list.push_back(run);
  }
  // Holds: carried to the end (a sound on release), and let go early (none).
  list.push_back({"hold",
                  3.4,
                  {{0.2, 1, true, false},
                   {1.2, 1, false, true},
                   {1.7, 2, true, false},
                   {2.0, 2, false, false},
                   {2.5, 3, true, false},
                   {3.2, 3, false, true}}});
  return list;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: key_sound_demo OUTDIR [ASSETS_DIR [MUSIC.wav]]\n");
    return 2;
  }
  const std::string out = argv[1];
  const std::string assets = argc >= 3 ? argv[2] : "assets/y2k";

  std::string error;
  std::vector<float> press = platform::decode_audio_file(assets + "/sounds/key-press.wav", kRate, &error);
  if (press.empty()) {
    std::fprintf(stderr, "key-press.wav: %s; using the built-in click\n", error.c_str());
    press = make_click(kRate);
  }
  std::vector<float> end = platform::decode_audio_file(assets + "/sounds/key-end.wav", kRate, &error);
  if (end.empty()) {
    std::fprintf(stderr, "key-end.wav: %s; using the built-in tick\n", error.c_str());
    end = make_tick(kRate);
  }
  std::vector<float> bright = platform::decode_audio_file(assets + "/sounds/key-bright.wav", kRate, &error);
  if (bright.empty()) {
    std::fprintf(stderr, "key-bright.wav: %s; the key has no sharp layer\n", error.c_str());
  }
  std::vector<float> music;
  if (argc >= 4) {
    music = platform::decode_audio_file(argv[3], kRate, &error);
    if (music.empty()) {
      std::fprintf(stderr, "%s: %s; the keys are rendered without music\n", argv[3], error.c_str());
    }
  }

  bool ok = true;
  for (const Scenario& scenario : scenarios()) {
    for (const bool plain : {false, true}) {
      const std::string path = out + "/" + scenario.name + (plain ? "-plain.wav" : ".wav");
      ok = write_wav(path,
                     render(scenario.events, scenario.seconds, plain, press, end, bright, nullptr)) &&
           ok;
      std::printf("%s\n", path.c_str());
      if (music.empty()) continue;
      const std::string over = out + "/" + scenario.name + (plain ? "-music-plain.wav" : "-music.wav");
      ok = write_wav(over,
                     render(scenario.events, scenario.seconds, plain, press, end, bright, &music)) &&
           ok;
      std::printf("%s\n", over.c_str());
    }
  }
  return ok ? 0 : 1;
}
