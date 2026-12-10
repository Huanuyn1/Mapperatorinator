// Measures where the delay between an input and its effects comes from.
//
// Every press flashes the window white and plays a click. Each one is logged
// with the timestamps needed to split the delay into its parts:
//
//   event_ns   when the system recorded the input
//   recv_ns    when this process read it from the event queue
//   flash_ns   when the frame that showed the flash was presented
//   audio_us   song time the audio clock reports for the moment of the input
//
// The first three are in the same monotonic clock, so their differences are
// the queue wait and the time to the next presented frame. The last one ties
// the input to the audio timeline, which is what the game judges against.
// What none of them can show is how long the display or the sound hardware
// take after that; for those, film the screen or record the output.

#include <SDL3/SDL.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "app/audio_assets.hpp"
#include "core/mixer.hpp"
#include "core/song_clock.hpp"
#include "platform/audio_output.hpp"
#include "platform/desktop/sdl_host.hpp"
#include "platform/host_time.hpp"
#include "platform/input.hpp"

namespace {

using namespace harker;
using namespace harker::platform;

constexpr int kSampleRate = 48000;
constexpr int kChannels = 2;

struct Row {
  int source = 0;
  int lane = 0;
  bool down = false;
  std::int64_t event_ns = 0;
  std::int64_t recv_ns = 0;
  std::int64_t flash_ns = 0;
  SongTime audio_us = -1;
  bool clock_locked = false;
};

struct Probe {
  Mixer* mixer = nullptr;
  int click = 0;
  SongClock clock;
  std::vector<Row> rows;
  std::size_t rows_without_flash = 0;
  bool flash = false;
};

const char* source_name(int source) {
  switch (static_cast<InputEvent::Source>(source)) {
    case InputEvent::Source::Keyboard: return "keyboard";
    case InputEvent::Source::Touch: return "touch";
    case InputEvent::Source::Mouse: return "mouse";
  }
  return "?";
}

void render_audio(void* ctx, float* out, std::size_t frames) noexcept {
  static_cast<Mixer*>(ctx)->render(out, frames);
}

void on_input(void* ctx, const InputEvent& event) {
  Probe& probe = *static_cast<Probe*>(ctx);
  // The probe measures lane presses. The window now also reports everything
  // that is not one (the pointer moving, keys that are not bound); skip those.
  if (event.lane < 0) return;
  Row row;
  row.source = static_cast<int>(event.source);
  row.lane = event.lane;
  row.down = event.down;
  row.event_ns = event.event_ns;
  row.recv_ns = event.recv_ns;
  row.clock_locked = probe.clock.locked();
  row.audio_us = probe.clock.locked() ? probe.clock.at(event.event_ns) : -1;
  probe.rows.push_back(row);

  if (event.down) probe.mixer->trigger(probe.click);
  probe.flash = event.down;
}

void usage(const char* argv0) {
  std::printf(
      "usage: %s [options]\n"
      "  --seconds N         how long to listen (default 30)\n"
      "  --out FILE          write the per-input log as CSV\n"
      "  --backend NAME      audio backend: auto, %s, null\n"
      "  --audio-target NAME device or PipeWire node to play through\n",
      argv0, [] {
        std::string names;
        for (const std::string& name : available_audio_backends()) {
          if (!names.empty()) names += ", ";
          names += name;
        }
        return names;
      }().c_str());
}

void summarise(const char* label, const std::vector<double>& values_ms) {
  if (values_ms.empty()) return;
  double sum = 0.0;
  double max = 0.0;
  for (double v : values_ms) {
    sum += v;
    if (v > max) max = v;
  }
  std::printf("%-28s mean %7.3f ms   max %7.3f ms   (n = %zu)\n", label,
              sum / static_cast<double>(values_ms.size()), max, values_ms.size());
}

}  // namespace

int main(int argc, char** argv) {
  int seconds = 30;
  std::string out_path;
  std::string backend = "auto";
  std::string target;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--help" || arg == "-h") {
      usage(argv[0]);
      return 0;
    }
    if (i + 1 >= argc) {
      std::fprintf(stderr, "missing value for %s\n", arg.c_str());
      return 2;
    }
    const std::string value = argv[++i];
    if (arg == "--seconds") {
      seconds = std::atoi(value.c_str());
    } else if (arg == "--out") {
      out_path = value;
    } else if (arg == "--backend") {
      backend = value;
    } else if (arg == "--audio-target") {
      target = value;
    } else {
      std::fprintf(stderr, "unknown option %s\n", arg.c_str());
      return 2;
    }
  }

  Probe probe;
  const std::vector<float> click = app::make_click(kSampleRate);
  Mixer mixer(kSampleRate, kChannels);
  probe.click = mixer.add_sample(click.data(), click.size());
  probe.mixer = &mixer;

  AudioConfig config;
  config.sample_rate = kSampleRate;
  config.channels = kChannels;
  config.render = &render_audio;
  config.ctx = &mixer;
  config.target = target;

  std::string error;
  std::unique_ptr<AudioOutput> audio = make_audio_output(config, backend, &error);
  if (audio == nullptr) {
    std::fprintf(stderr, "audio: %s\n", error.c_str());
    return 1;
  }

  SdlHost host;
  SdlHost::Options host_options;
  host_options.title = "harker touch probe";
  host_options.resizable = false;
  if (!host.init(host_options, &error)) {
    std::fprintf(stderr, "video: %s\n", error.c_str());
    audio->stop();
    return 1;
  }
  std::printf("audio: %s\nPress D F J K, click, or touch. Escape ends the run.\n", audio->name());

  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
  while (std::chrono::steady_clock::now() < deadline) {
    if (!host.poll(&probe, &on_input, nullptr)) break;

    SDL_SetRenderDrawColor(host.renderer(), probe.flash ? 255 : 0, probe.flash ? 255 : 0,
                           probe.flash ? 255 : 0, 255);
    SDL_RenderClear(host.renderer());
    if (!probe.flash) {
      SDL_SetRenderDrawColor(host.renderer(), 200, 200, 210, 255);
      SDL_SetRenderScale(host.renderer(), 2.0f, 2.0f);
      SDL_RenderDebugText(host.renderer(), 40.0f, 40.0f, "harker touch probe");
      SDL_RenderDebugText(host.renderer(), 40.0f, 64.0f,
                          "every press flashes white and plays a click");
      SDL_SetRenderScale(host.renderer(), 1.0f, 1.0f);
    }
    SDL_RenderPresent(host.renderer());

    // Everything read in this pass reached the screen in this frame.
    const std::int64_t presented = host_now_ns();
    for (; probe.rows_without_flash < probe.rows.size(); ++probe.rows_without_flash) {
      probe.rows[probe.rows_without_flash].flash_ns = presented;
    }

    probe.clock.update(audio->clock());
  }

  audio->stop();
  host.shutdown();

  if (!out_path.empty()) {
    std::FILE* out = std::fopen(out_path.c_str(), "w");
    if (out == nullptr) {
      std::fprintf(stderr, "cannot write %s\n", out_path.c_str());
      return 1;
    }
    std::fprintf(out, "source,lane,down,event_ns,recv_ns,flash_ns,audio_us,clock_locked\n");
    for (const Row& row : probe.rows) {
      std::fprintf(out, "%s,%d,%d,%lld,%lld,%lld,%lld,%d\n", source_name(row.source), row.lane,
                   row.down ? 1 : 0, static_cast<long long>(row.event_ns),
                   static_cast<long long>(row.recv_ns), static_cast<long long>(row.flash_ns),
                   static_cast<long long>(row.audio_us), row.clock_locked ? 1 : 0);
    }
    std::fclose(out);
    std::printf("wrote %zu rows to %s\n", probe.rows.size(), out_path.c_str());
  }

  std::vector<double> queue_ms;
  std::vector<double> flash_ms;
  for (const Row& row : probe.rows) {
    if (!row.down) continue;
    queue_ms.push_back(static_cast<double>(row.recv_ns - row.event_ns) / 1e6);
    flash_ms.push_back(static_cast<double>(row.flash_ns - row.event_ns) / 1e6);
  }
  summarise("queue wait (recv - event)", queue_ms);
  summarise("to flash (flash - event)", flash_ms);
  return 0;
}
