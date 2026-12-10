// Tests for the parts of the platform layer that name keys. The names in the
// configuration file are this platform's own, so this needs SDL.
#include <SDL3/SDL.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>

#include "platform/audio_output.hpp"
#include "platform/desktop/keymap_sdl.hpp"
#include "platform/host_time.hpp"
#include "platform/keymap.hpp"

using namespace harker;
using namespace harker::platform;

namespace {

int g_checks = 0;
int g_failures = 0;

#define CHECK(cond)                                                 \
  do {                                                              \
    ++g_checks;                                                     \
    if (!(cond)) {                                                  \
      ++g_failures;                                                 \
      std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    }                                                               \
  } while (0)

void test_key_names() {
  // The spelling SDL uses, in any case.
  CHECK(scancode_for_key_name("D") == SDL_SCANCODE_D);
  CHECK(scancode_for_key_name("d") == SDL_SCANCODE_D);
  CHECK(scancode_for_key_name("Left Shift") == SDL_SCANCODE_LSHIFT);
  CHECK(scancode_for_key_name("left shift") == SDL_SCANCODE_LSHIFT);
  CHECK(scancode_for_key_name("Space") == SDL_SCANCODE_SPACE);
  CHECK(scancode_for_key_name("1") == SDL_SCANCODE_1);
  // The symbols, and the words people write for them.
  CHECK(scancode_for_key_name(";") == SDL_SCANCODE_SEMICOLON);
  CHECK(scancode_for_key_name("semicolon") == SDL_SCANCODE_SEMICOLON);
  CHECK(scancode_for_key_name("'") == SDL_SCANCODE_APOSTROPHE);
  CHECK(scancode_for_key_name(".") == SDL_SCANCODE_PERIOD);
  CHECK(scancode_for_key_name("period") == SDL_SCANCODE_PERIOD);
  CHECK(scancode_for_key_name("esc") == SDL_SCANCODE_ESCAPE);
  CHECK(scancode_for_key_name("shift") == SDL_SCANCODE_LSHIFT);
  // Every key the 3D console can bind.
  for (const char* name : {"A", "S", "D", "F", "G", "H", "J", "K", "L", ";", "'", "."}) {
    CHECK(scancode_for_key_name(name) != SDL_SCANCODE_UNKNOWN);
  }
  CHECK(scancode_for_key_name("nonsense") == SDL_SCANCODE_UNKNOWN);
  CHECK(scancode_for_key_name("") == SDL_SCANCODE_UNKNOWN);
}

void test_validate_keymap() {
  std::string error;
  Keymap good;
  good.bindings = {{"D", 0}, {"F", 1}, {"Left Shift", 2}, {";", 3}};
  CHECK(validate_keymap(good, &error));
  CHECK(error.empty());

  Keymap bad;
  bad.bindings = {{"D", 0}, {"Nonsense", 1}};
  error.clear();
  CHECK(!validate_keymap(bad, &error));
  CHECK(error.find("Nonsense") != std::string::npos);
}

// The host clock and the platform's own clock are two readings of the same
// passage of time. The conversion between them is what lets an audio backend's
// timestamps be compared with an input event's timestamp.
void test_host_clock() {
  // Both clocks run forwards.
  const std::int64_t host_first = host_now_ns();
  const std::int64_t host_second = host_now_ns();
  CHECK(host_second >= host_first);
  const std::int64_t native_first = native_now_ns();
  const std::int64_t native_second = native_now_ns();
  CHECK(native_second >= native_first);

  // A native timestamp lands in the host domain, close to where it was taken.
  const std::int64_t native = native_now_ns();
  const std::int64_t converted = host_from_native_clock(native);
  const std::int64_t host = host_now_ns();
  CHECK(converted - host < 50'000'000);
  CHECK(host - converted < 50'000'000);

  // The conversion moves a timestamp, it does not change the intervals
  // between them. This is what a judgement depends on: two readings of the
  // same clock must stay the same distance apart after the conversion.
  const std::int64_t native_a = native_now_ns();
  const std::int64_t host_a = host_from_native_clock(native_a);
  const std::int64_t native_b = native_now_ns();
  const std::int64_t host_b = host_from_native_clock(native_b);
  CHECK(host_b - host_a > 0);
  CHECK((host_b - host_a) - (native_b - native_a) < 1'000'000);
  CHECK((native_b - native_a) - (host_b - host_a) < 1'000'000);

  // A timestamp from another clock, or one too old to mean "now", is refused:
  // the result is the current host time instead of the converted value.
  const std::int64_t stale = host_from_native_clock(native - 5'000'000'000);
  const std::int64_t after = host_now_ns();
  CHECK(stale <= after);
  CHECK(after - stale < 50'000'000);
}

// The audio thread publishes a clock sample and the game thread reads it. A
// reader must never see a sample that mixes two publishes: the frames of one
// and the rate of another would move the song clock.
//
// On x86 the stores come out in order and this cannot fail. It is here so the
// property is stated, and so the test exists for the weakly ordered
// architectures where it can.
void test_clock_mailbox() {
  ClockMailbox mailbox;
  constexpr int kPublishes = 100000;
  std::atomic<bool> done{false};

  std::thread writer([&] {
    for (int i = 1; i <= kPublishes; ++i) {
      ClockSample sample;
      sample.frames = i;
      sample.host_ns = i * 1000;
      sample.rate = 48000 + (i % 2);
      mailbox.publish(sample);
    }
    done.store(true, std::memory_order_release);
  });

  int mixed = 0;
  while (!done.load(std::memory_order_acquire)) {
    const ClockSample sample = mailbox.read();
    if (sample.rate == 0) {
      // Nothing published yet, or a sample mixed with the empty start state.
      if (sample.frames != 0 || sample.host_ns != 0) ++mixed;
      continue;
    }
    if (sample.host_ns != sample.frames * 1000) ++mixed;
    if (sample.rate != 48000 + (sample.frames % 2)) ++mixed;
  }
  writer.join();
  CHECK(mixed == 0);
}

}  // namespace

int main() {
  struct Test {
    const char* name;
    void (*run)();
  };
  const Test tests[] = {
      {"key_names", test_key_names},
      {"validate_keymap", test_validate_keymap},
      {"host_clock", test_host_clock},
      {"clock_mailbox", test_clock_mailbox},
  };
  for (const Test& test : tests) {
    const int before = g_failures;
    test.run();
    std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", test.name);
  }
  std::printf("%d checks, %d failures\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
