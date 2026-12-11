// Offscreen screenshots of the game screen: builds fixed frames and writes
// them as PNGs. Lives outside the repository's sources (in build/shot, which
// git ignores); compiled against the worktree, so it shows exactly what the
// program draws.
//
//   SDL_VIDEODRIVER=offscreen ./shot OUTDIR
#include <SDL3/SDL.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "app/config.hpp"
#include "app/environment.hpp"
#include "app/menu/menu.hpp"
#include "app/menu/pages.hpp"
#include "app/overlay/overlay.hpp"
#include "app/game/view.hpp"
#include "platform/host_time.hpp"
#include "platform/input.hpp"
#include "core/chart.hpp"
#include "core/judge.hpp"

using namespace harker;
using namespace harker::app;

namespace {

// The song time every frame is built around, in microseconds.
constexpr SongTime kBase = 4'000'000;

struct Scenario {
  const char* name;
  SongTime at;                    // the frame is drawn this long after kBase
  std::vector<Judgement> results; // what the judge has decided so far
  std::array<bool, kGameLanes> down;
  bool debug;
  const char* language = "english";
  int quality = 2;  // how much of the picture behind the road is drawn
};

Chart make_chart() {
  Chart chart;
  chart.title = "夏影 — 君の名は。 (中文标题测试)";
  chart.lanes = 4;
  chart.notes = {
      {kBase - 900'000, kBase - 900'000, 0},
      {kBase - 700'000, kBase - 700'000, 1},
      {kBase - 500'000, kBase - 500'000, 2},
      {kBase - 300'000, kBase - 300'000, 3},
      // a chord that is being judged
      {kBase - 30'000, kBase - 30'000, 0},
      {kBase - 30'000, kBase - 30'000, 1},
      {kBase - 30'000, kBase - 30'000, 2},
      {kBase - 30'000, kBase - 30'000, 3},
      // a hold
      {kBase + 150'000, kBase + 650'000, 1},
      // notes on the road
      {kBase + 300'000, kBase + 300'000, 2},
      {kBase + 300'000, kBase + 300'000, 3},
      {kBase + 520'000, kBase + 520'000, 0},
      {kBase + 760'000, kBase + 760'000, 1},
      {kBase + 1'000'000, kBase + 1'000'000, 2},
      {kBase + 1'180'000, kBase + 1'180'000, 3},
  };
  return chart;
}

// A track for the picture behind the road to listen to: a kick on every beat,
// a snare on the off beats, hats, a bass line and a pad, at 120 BPM, sixteen
// seconds long. The program plays the chart's own music; the screenshots have
// none, so they make some.
std::vector<float> make_music() {
  constexpr int kRate = 48000;
  constexpr double kSeconds = 16.0;
  constexpr double kBeat = 0.5;
  constexpr double kPi = 3.14159265358979323846;
  std::vector<float> music(static_cast<std::size_t>(kRate * kSeconds), 0.0f);
  std::uint32_t seed = 20261211u;
  const auto noise = [&seed]() {
    seed = seed * 1664525u + 1013904223u;
    return static_cast<float>(seed >> 8) / 8388608.0f - 1.0f;
  };
  const auto add = [&](double start, double length, const auto& sample) {
    const std::size_t count = static_cast<std::size_t>(length * kRate);
    const std::size_t base = static_cast<std::size_t>(start * kRate);
    for (std::size_t i = 0; i < count; ++i) {
      music[(base + i) % music.size()] += sample(static_cast<double>(i) / kRate);
    }
  };
  const double beats = kSeconds / kBeat;
  for (int b = 0; b < beats; ++b) {
    add(b * kBeat, 0.5, [](double t) {
      return static_cast<float>(0.9 * std::sin(2.0 * kPi * (48.0 * t + 80.0 * 0.035 * (1.0 - std::exp(-t / 0.035)))) *
                              std::exp(-t / 0.17));
    });
  }
  for (int b = 1; b < beats; b += 2) {
    add(b * kBeat, 0.3, [&](double t) { return 0.32f * noise() * static_cast<float>(std::exp(-t / 0.08)); });
  }
  for (int b = 0; b < beats * 2; ++b) {
    add(b * kBeat / 2, 0.1, [&](double t) { return 0.10f * noise() * static_cast<float>(std::exp(-t / 0.018)); });
  }
  const double roots[4] = {55.0, 43.65, 65.41, 49.0};
  for (int bar = 0; bar < static_cast<int>(kSeconds / (kBeat * 4)); ++bar) {
    const double hz = roots[bar % 4];
    for (int k = 0; k < 8; ++k) {
      add(bar * kBeat * 4 + k * kBeat / 2, 0.24, [hz](double t) {
        return static_cast<float>(0.38 * std::tanh(2.2 * std::sin(2.0 * kPi * hz * t)) * std::exp(-t / 0.16));
      });
    }
    for (const double partial : {1.0, 1.189, 1.498, 2.0, 2.378}) {
      add(bar * kBeat * 4, 2.0, [hz, partial](double t) {
        return static_cast<float>(0.045 * std::sin(2.0 * kPi * hz * 4.0 * partial * t) *
                                  std::min(1.0, t / 0.15) * std::exp(-t / 1.4));
      });
    }
  }
  return music;
}

// Writes what the renderer holds as a PNG. `calls` is how many drawing calls
// went into it.
bool write_png(SDL_Renderer* renderer, const std::string& path, std::uint64_t calls) {
  SDL_Surface* pixels = SDL_RenderReadPixels(renderer, nullptr);
  if (pixels == nullptr) {
    std::fprintf(stderr, "SDL_RenderReadPixels: %s\n", SDL_GetError());
    return false;
  }
  const bool ok = SDL_SavePNG(pixels, path.c_str());
  SDL_DestroySurface(pixels);
  if (!ok) std::fprintf(stderr, "SDL_SavePNG: %s\n", SDL_GetError());
  std::printf("%s: %llu draw calls\n", path.c_str(), static_cast<unsigned long long>(calls));
  return ok;
}

bool save(Environment& env, SDL_Renderer* renderer, const std::string& path) {
  env.draw();
  return write_png(renderer, path, env.paint().draw_calls());
}

// A card drawn with the shapes of the presentation layer: a block with both
// ends cut, the triangle that marks it, a 1px rule, a line that is not
// straight across the screen, and lines of text with letter spacing. It is
// not a screen of the program; it shows what the primitives draw.
//
// Under each line of text is a rule exactly as wide as the line measures, so
// a width that is measured differently from the way it is drawn shows.
bool primitives_card(Environment& env, SDL_Renderer* renderer, const std::string& path) {
  Paint& paint = env.paint();
  const Theme& theme = env.theme();
  const Font& hud = env.resources().hud();
  const Font& mono = env.resources().mono();
  const Font& regular = env.resources().regular();
  paint.clear(theme.color.term.background);

  const float left = 160.0f;
  const float spacing = 0.35f;
  std::vector<SDL_Vertex> shapes;
  // The selected item: a block 72 high cut by 72 at each end, and the
  // triangle in front of it.
  const geometry::Vec2 block{left, 250.0f};
  const float block_w = 560.0f;
  const float block_h = 72.0f;
  Paint::append_polygon(shapes, geometry::cut_block(block, block_w, block_h, block_h),
                 theme.color.accent);
  Paint::append_polygon(shapes, geometry::triangle_right({left - 48.0f, block.y + 20.0f}, 32.0f, 32.0f),
                 theme.color.accent);
  // A rule 1 pixel high, and a line that runs across the card at a slant.
  Paint::append_line(shapes, {left, 400.0f}, {1120.0f, 400.0f}, 1.0f, theme.color.term.dim);
  Paint::append_line(shapes, {left, 620.0f}, {1120.0f, 500.0f}, 3.0f, theme.color.term.text);
  paint.geometry(shapes.data(), static_cast<int>(shapes.size()));

  // A word in the block, centred on the width it measures at.
  const std::string_view word = "PLAY";
  const float word_w = hud.measure(word, 1.0f, spacing);
  hud.draw(paint, block.x + (block_w - word_w) / 2.0f, block.y + (block_h - hud.height()) / 2.0f,
           word, theme.color.term.background, 1.0f, spacing);
  // The same word without spacing, in the small face, and Chinese with it.
  const std::string_view plain = "PLAY";
  mono.draw(paint, left, 120.0f, plain, theme.color.term.text, 1.0f);
  const std::string_view chinese = "开始游戏";
  regular.draw(paint, left, 150.0f, chinese, theme.color.term.text, 1.0f, spacing);

  // The rules under the three lines of text.
  std::vector<SDL_Vertex> rules;
  Paint::append_line(rules, {left, 140.0f}, {left + mono.measure(plain, 1.0f), 140.0f}, 1.0f,
              theme.color.term.dim);
  Paint::append_line(rules, {left, 182.0f}, {left + regular.measure(chinese, 1.0f, spacing), 182.0f}, 1.0f,
              theme.color.term.dim);
  Paint::append_line(rules, {block.x + (block_w - word_w) / 2.0f, block.y + block_h + 6.0f},
              {block.x + (block_w + word_w) / 2.0f, block.y + block_h + 6.0f}, 1.0f,
              theme.color.term.dim);
  paint.geometry(rules.data(), static_cast<int>(rules.size()));

  // What each thing is.
  mono.draw(paint, left, 90.0f, "no spacing", theme.color.term.dim, 1.0f);
  mono.draw(paint, left, 210.0f, "spacing 0.35", theme.color.term.dim, 1.0f);
  mono.draw(paint, left, 420.0f, "cut block + triangle", theme.color.term.dim, 1.0f);
  mono.draw(paint, left, 640.0f, "line, 3px", theme.color.term.dim, 1.0f);
  return write_png(renderer, path, paint.draw_calls());
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: shot OUTDIR [--primitives]\n");
    return 2;
  }
  const std::string out = argv[1];

  if (!SDL_Init(SDL_INIT_VIDEO)) {
    std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
    return 1;
  }
  SDL_Window* window = SDL_CreateWindow("shot", 1280, 720, SDL_WINDOW_HIDDEN);
  if (window == nullptr) {
    std::fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
    return 1;
  }
  SDL_Renderer* renderer = SDL_CreateRenderer(window, "software");
  if (renderer == nullptr) {
    std::fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError());
    return 1;
  }
  SDL_SetRenderLogicalPresentation(renderer, 1280, 720, SDL_LOGICAL_PRESENTATION_LETTERBOX);

  Environment env;
  env.init(renderer, 1280, 720);

  // `shot OUTDIR --primitives` draws the card of shapes and nothing else.
  if (argc >= 3 && std::strcmp(argv[2], "--primitives") == 0) {
    const bool ok = primitives_card(env, renderer, out + "/primitives.png");
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return ok ? 0 : 1;
  }

  const std::vector<Scenario> scenarios = {
      // Nothing judged, nothing in a key: the keys show their names.
      {"idle", -400'000, {}, {false, false, false, false}, false},
      // Two notes inside the keys: the screens show them as rows of #.
      {"in-key", 30'000, {}, {false, false, false, false}, false},
      // A chord judged a moment ago: gold, blue, blue, red.
      {"judged",
       -5'000,
       {{4, Grade::Perfect, -3'000, false},
        {5, Grade::Great, 8'000, false},
        {6, Grade::Good, 20'000, false},
        {7, Grade::Miss, 0, false}},
       {false, false, false, false},
       false},
      // The same chord 100 ms later: the screens are fading back.
      {"judged-100ms",
       95'000,
       {{4, Grade::Perfect, -3'000, false},
        {5, Grade::Great, 8'000, false},
        {6, Grade::Good, 20'000, false},
        {7, Grade::Miss, 0, false}},
       {false, false, false, false},
       false},
      // A hold being held: the head was hit, the tail is still on its way.
      {"held",
       300'000,
       {{8, Grade::Perfect, 12'000, false}},
       {false, true, false, false},
       false},
      // The same hold, 350 ms after its head: a hold longer than a third of
      // a second used to vanish here.
      {"held-long", 500'000, {{8, Grade::Perfect, 12'000, false}}, {false, true, false, false}, false},
      // Let go early: the tail stays on the road, dead, until its time is over.
      {"released-early",
       300'000,
       {{8, Grade::Perfect, 12'000, false}, {8, Grade::Miss, 0, true}},
       {false, false, false, false},
       false},
      // With the developer information.
      {"debug", -400'000, {}, {false, true, false, false}, true},
      // The words in Chinese, as they are when the menu is in Chinese.
      {"chinese", -400'000, {}, {false, false, false, false}, false, "chinese"},
      // The same moment as `judged`, with less of the picture behind the
      // road: the light version, and none at all.
      {"quality-1",
       -5'000,
       {{4, Grade::Perfect, -3'000, false},
        {5, Grade::Great, 8'000, false},
        {6, Grade::Good, 20'000, false},
        {7, Grade::Miss, 0, false}},
       {false, false, false, false},
       false,
       "english",
       1},
      {"quality-0",
       -5'000,
       {{4, Grade::Perfect, -3'000, false},
        {5, Grade::Great, 8'000, false},
        {6, Grade::Good, 20'000, false},
        {7, Grade::Miss, 0, false}},
       {false, false, false, false},
       false,
       "english",
       0},
  };

  Chart chart = make_chart();
  const std::vector<float> music = make_music();
  Score score;
  score.perfect = 31;
  score.great = 5;
  score.good = 2;
  score.miss = 1;
  score.combo = 17;
  score.max_combo = 23;
  score.points = 612'345;
  score.judged = 39;
  score.total = 59;
  score.hits = 38;
  score.mean_delta = -4'200;

  bool ok = true;
  for (const Scenario& scenario : scenarios) {
    ViewState state;
    state.chart = &chart;
    state.score = &score;
    state.results = &scenario.results;
    state.clock = nullptr;
    state.audio_name = "null";
    state.sample_rate = 48000;
    state.music = music.data();
    state.music_frames = music.size();
    state.song_now = kBase + scenario.at;
    state.song_end = 60'000'000;
    state.host_now_ns = 10'000'000'000;
    state.lane_down = scenario.down;
    state.last_judgement_ns = state.host_now_ns - 120'000'000;
    state.has_judgement = !scenario.results.empty();

    View view;
    ViewSettings settings;
    settings.debug = scenario.debug;
    settings.language = scenario.language;
    settings.show_fps = false;
    settings.quality = scenario.quality;
    view.set_settings(settings);
    view.set_state(&state);
    env.set_screen(&view);
    // The picture behind the road is a feedback buffer: it holds what the
    // last second and a half of music left in it. Those frames are drawn at
    // 60 a second before the one that is saved.
    constexpr int kWarmUp = 90;
    for (int i = kWarmUp; i > 0; --i) {
      state.song_now = kBase + scenario.at - static_cast<SongTime>(i) * 16'667;
      state.host_now_ns = 10'000'000'000 - static_cast<std::int64_t>(i) * 16'666'667;
      env.draw();
    }
    ok = save(env, renderer, out + "/" + scenario.name + ".png") && ok;
  }

  // The countdown: an empty playfield with a number over it.
  {
    Chart empty;
    Score zero;
    std::vector<Judgement> none;
    ViewState state;
    state.chart = &empty;
    state.score = &zero;
    state.results = &none;
    state.host_now_ns = platform::host_now_ns();
    View view;
    view.set_state(&state);
    view.start_countdown(state.host_now_ns + 2'400'000'000);
    env.set_screen(&view);
    ok = save(env, renderer, out + "/countdown.png") && ok;
  }

  // The blocks over the game screen: paused, and over.
  {
    Overlay overlay;
    overlay.init(env.theme(), env.resources(), 1280, 720);
    overlay.set_title("PAUSED");
    overlay.set_lines({"The song is waiting.", "Esc carries on."});
    overlay.set_buttons({"RESUME", "RESTART", "MAIN MENU"});
    env.push_modal(&overlay);
    ok = save(env, renderer, out + "/overlay-paused.png") && ok;
    env.pop_modal();
    env.draw();  // the first window is gone before the second is drawn over it
    overlay.set_title("RESULT");
    overlay.set_lines({"score    0612345", "perfect  31   great 5", "good     2   miss 1",
                       "max combo 23", "mean offset -4.20 ms"});
    overlay.set_buttons({"PLAY AGAIN", "MAIN MENU"});
    env.push_modal(&overlay);
    ok = save(env, renderer, out + "/overlay-result.png") && ok;
    env.pop_modal();
  }

  // The startup menu: each of its pages, driven with the keyboard.
  {
    Menu menu;
    Config config = Config::defaults();
    config.menu.language = "chinese";
    config.menu.music_dir = out + "/music";
    // A path that does not exist: the menu writes its settings back on exit.
    menu.init(env.theme(), env.resources(), env.paint(), 1280, 720, &config,
              "/nonexistent/harker.conf");
    env.set_screen(&menu);
    SDL_Delay(1800);  // the boot log has gone by then
    const auto key = [&](SDL_Keycode which) {
      platform::InputEvent event;
      event.source = platform::InputEvent::Source::Keyboard;
      event.down = true;
      event.key = which;
      menu.handle_event(event);
    };
    // A page opens when the block that was chosen has broken: a quarter of
    // a second later.
    const auto settle = [] { SDL_Delay(320); };
    ok = save(env, renderer, out + "/menu.png") && ok;                  // the main menu
    key(SDLK_1);                                                        // play with nothing chosen
    ok = save(env, renderer, out + "/menu-drive-empty.png") && ok;
    key(SDLK_RETURN);                                                   // dismiss the note
    // The selection gliding from one item to the next: three frames of it.
    key(SDLK_DOWN);
    env.draw();
    ok = write_png(renderer, out + "/menu-select-1.png", env.paint().draw_calls()) && ok;
    SDL_Delay(40);
    env.draw();
    ok = write_png(renderer, out + "/menu-select-2.png", env.paint().draw_calls()) && ok;
    SDL_Delay(60);
    env.draw();
    ok = write_png(renderer, out + "/menu-select-3.png", env.paint().draw_calls()) && ok;
    key(SDLK_UP);
    key(SDLK_3);                                                        // the library
    settle();
    ok = save(env, renderer, out + "/menu-library.png") && ok;
    key(SDLK_ESCAPE);
    key(SDLK_2);                                                        // the options
    settle();
    ok = save(env, renderer, out + "/menu-options.png") && ok;
    for (int i = 0; i < menu::options_page::KeyBindings; ++i) key(SDLK_DOWN);
    key(SDLK_RETURN);                                                   // the key bindings
    ok = save(env, renderer, out + "/menu-keys.png") && ok;
    key(SDLK_ESCAPE);
    key(SDLK_ESCAPE);
    // The block of the selected item breaking: three frames of it.
    key(SDLK_RETURN);
    env.draw();
    ok = write_png(renderer, out + "/menu-break-1.png", env.paint().draw_calls()) && ok;
    SDL_Delay(90);
    env.draw();
    ok = write_png(renderer, out + "/menu-break-2.png", env.paint().draw_calls()) && ok;
    SDL_Delay(90);
    env.draw();
    ok = write_png(renderer, out + "/menu-break-3.png", env.paint().draw_calls()) && ok;
    settle();
    // The page that says what is being made, and why it stopped.
    menu.show_download("君の名は", true);
    menu.set_download_progress(0.42, "listening to the audio");
    ok = save(env, renderer, out + "/menu-download.png") && ok;
    menu.show_download_error("the chart generator could not be made");
    ok = save(env, renderer, out + "/menu-download-error.png") && ok;
    menu.close_download();
  }

  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return ok ? 0 : 1;
}
