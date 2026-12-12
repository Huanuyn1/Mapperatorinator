#include "app/app.hpp"

#include <atomic>
#include <cctype>
#include <filesystem>
#include <mutex>
#include <thread>

#include "app/library.hpp"
#include "app/package_source.hpp"

#include <cstdio>
#include <exception>
#include <stdexcept>
#include <thread>

#include "app/audio_assets.hpp"
#include "app/chart_source.hpp"
#include "app/game/melody.hpp"
#include "app/key_sound.hpp"
#include "app/overlay_text.hpp"
#include "app/playfield_layout.hpp"
#include "app/resources.hpp"
#include "platform/audio_decode.hpp"
#include "platform/host_time.hpp"
#include "platform/keymap.hpp"

namespace harker::app {
namespace {

constexpr int kSampleRate = 48000;
constexpr int kChannels = 2;

// How long the piece of music a key plays is: the same as the key's own
// sound, so that the two feel the same length.
constexpr std::size_t kSamplerFrames = 4320;  // 90 ms

// The audio callback only mixes; it never allocates and never locks.
void render_audio(void* ctx, float* out, std::size_t frames) noexcept {
  static_cast<Mixer*>(ctx)->render(out, frames);
}

// The song's callback: the music first, then the keys on top of it, then the
// sum through the limiter. The keys are mixed to be heard over the music, so
// the two together go past full scale at a loud passage; the limiter bends
// that instead of letting the device cut it off.
void render_game_audio(void* ctx, float* out, std::size_t frames) noexcept {
  auto* game = static_cast<GameAudioContext*>(ctx);
  game->mixer->render(out, frames);
  game->keys->render(out, frames);
  KeySound::limit(out, frames * kChannels);
}

// The words of the window over the game, in the language the menu is in now.
// The menu can switch language at any time, so this is read every time a
// window opens and not kept from the start.
const overlay_text::Strings& overlay_strings(const Config& config) {
  return config.menu.language == "chinese" ? overlay_text::kChinese : overlay_text::kEnglish;
}

// The extension of a file, lower case, with the dot. Empty when it has none.
std::string lower_extension(const std::string& path) {
  std::string ext = std::filesystem::path(path).extension().string();
  for (char& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return ext;
}

// The audio formats the file dialog offers. The game only decodes WAV itself;
// anything else has its WAV made for it by the generator's service side (see
// docs/generator-api.md, section 10).
const char* const kImportAudioPattern = "wav;mp3;ogg;m4a;flac";

}  // namespace

bool App::init(const Options& options, std::string* error) {
  options_ = options;

  // The configuration.
  try {
    std::string read_error;
    config_ = Config::load(options_.config_path, &read_error);
    if (!read_error.empty()) {
      if (error != nullptr) *error = read_error;
      return false;
    }
    // The key names are the platform's own, so only the platform can say
    // whether they exist.
    if (!platform::validate_keymap(config_.keymap, &read_error)) {
      if (error != nullptr) *error = read_error;
      return false;
    }
  } catch (const std::exception& e) {
    if (error != nullptr) *error = e.what();
    return false;
  }

  // The chart and the audio that goes with it: a file, a chart generated for
  // an audio file, or the built-in demo. What the command line says about the
  // generator wins over the file for this run only, so a menu that saves the
  // settings later does not write it down.
  Config source_config = config_;
  if (options_.difficulty_given) source_config.generator.difficulty = options_.difficulty;
  if (!options_.generator.empty()) source_config.generator.backend = options_.generator;
  ChartSource source;
  if (!load_chart_source(source_config, options_.chart_path, options_.audio_path, &source,
                         error)) {
    return false;
  }
  // The game always plays four lanes, so the chart's columns were mapped onto
  // them before the judge sees the notes.
  chart_ = source.chart;
  print_chart_summary(chart_);
  if (source.source_columns != chart_.lanes || source.dropped > 0) {
    std::string used;
    for (std::size_t i = 0; i < source.selection.size(); ++i) {
      if (i > 0) used += ",";
      used += source.selection[i] < 0 ? "-" : std::to_string(source.selection[i]);
    }
    std::printf("lanes: %d chart columns -> %d lanes (source %s)", source.source_columns,
                chart_.lanes, used.c_str());
    if (source.dropped > 0) std::printf(", %zu notes dropped", source.dropped);
    std::printf("\n");
  }

  // The music and the hit sound, mixed by the audio callback. They are
  // prepared before the song starts, so the callback never allocates.
  std::string music_note;
  if (!source.audio_path.empty()) {
    std::string load_error;
    music_ = platform::decode_audio_file(source.audio_path, kSampleRate, &load_error);
    if (music_.empty()) {
      // An audio file the player named, or the generator handed over, has to
      // play: a guide track would only hide that it cannot.
      if (source.origin == ChartSource::Origin::Generator || !options_.audio_path.empty()) {
        if (error != nullptr) {
          *error = "could not load " + source.audio_path + ": " + load_error;
        }
        return false;
      }
      // Why the file was not used is worth saying; the guide track below is
      // only a substitute for it.
      music_note = "could not load " + source.audio_path + ": " + load_error;
    } else {
      music_note = "music: " + source.audio_path;
      if (source.origin == ChartSource::Origin::Generator) {
        // The chart was made for this audio: no note may end after it does.
        const SongTime duration =
            static_cast<SongTime>(music_.size()) * kMicrosPerSecond / kSampleRate;
        if (!check_audio_span(chart_, duration, error)) return false;
      }
    }
  }
  if (music_.empty()) {
    // No usable audio file: the demo gets a beat, anything else a tick per note.
    music_ = source.origin == ChartSource::Origin::Demo
                 ? make_metronome(chart_.last_time() + kMicrosPerSecond, millis(500), kSampleRate)
                 : make_note_ticks(chart_, kSampleRate);
    if (music_note.empty()) {
      music_note = "no audio file, playing a guide track";
    } else {
      music_note += "; playing a guide track";
    }
  }
  // The note is only worth printing when there is something in it.
  if (!music_note.empty()) std::printf("%s\n", music_note.c_str());
  // The key sounds are assets, so that they can be swapped without a
  // rebuild; the synthesized click and tick are the fallback when the assets
  // are absent.
  const std::string asset_root = asset_dir();
  const auto load_sound = [&](const char* name, std::vector<float>* out) {
    if (asset_root.empty()) return false;
    std::string sound_error;
    *out = platform::decode_audio_file(asset_root + name, kSampleRate, &sound_error);
    if (out->empty()) {
      std::fprintf(stderr, "key sound: %s: %s; using the built-in one\n", name, sound_error.c_str());
    }
    return !out->empty();
  };
  if (!load_sound("/sounds/key-press.wav", &key_press_)) key_press_ = make_click(kSampleRate);
  if (!load_sound("/sounds/key-end.wav", &key_end_)) key_end_ = make_tick(kSampleRate);
  // The sharp layer is optional: without it the key is only its round body.
  if (!asset_root.empty()) {
    std::string sound_error;
    key_bright_ = platform::decode_audio_file(asset_root + "/sounds/key-bright.wav", kSampleRate,
                                               &sound_error);
    if (key_bright_.empty()) {
      std::fprintf(stderr, "key sound: /sounds/key-bright.wav: %s; the key stays round\n",
                   sound_error.c_str());
    }
  }
  chime_ = make_chime(kSampleRate);
  tick_ = make_tick(kSampleRate);

  // The window.
  if (options_.headless) {
    SDL_Init(0);  // no subsystems: just the SDL tick counter used for host time
  } else {
    host_ = std::make_unique<platform::SdlHost>();
    platform::SdlHost::Options host_options;
    host_options.title = "harker";
    host_options.lanes = chart_.lanes;
    // The lanes are drawn with this layout, so a touch has to be mapped with
    // the same numbers. The theme can be swapped at run time; this is the
    // one it starts with.
    const platform::Playfield field =
        make_playfield(default_theme().layout.game, host_options.width, chart_.lanes);
    host_options.lane_width = field.lane_width;
    host_options.lane_gap = field.lane_gap;
    host_options.keymap = config_.keymap;
    if (!host_->init(host_options, error)) return false;
    // Which renderer the window got. Without a GPU the picture is drawn on
    // the processor, where a frame of the menu or of the playfield costs tens
    // of milliseconds.
    const char* renderer_name = SDL_GetRendererName(host_->renderer());
    std::printf("video: %s renderer, %d x %d logical\n",
                renderer_name != nullptr ? renderer_name : "unknown", host_->width(),
                host_->height());
    if (renderer_name != nullptr && std::string(renderer_name) == "software") {
      std::fprintf(stderr,
                   "video: no GPU renderer, the picture is drawn in software and will be slow\n");
    }
    // The environment every screen is drawn in: the renderer, the theme, the
    // fonts and the pictures.
    env_.init(host_->renderer(), host_->width(), host_->height());
    view_ = std::make_unique<View>();
  }

  // The menu. It is the first screen; it says when the player wants to play.
  if (host_ && !options_.skip_menu) {
    menu_ = std::make_unique<Menu>();
    menu_->init(env_.theme(), env_.resources(), env_.paint(), host_->width(), host_->height(),
                &config_, options_.config_path);
    env_.set_screen(menu_.get());
    start_ui_audio();
  }

  // The window that sits over the game: the pause window and the result
  // window.
  if (host_ != nullptr) {
    overlay_ = std::make_unique<Overlay>();
    overlay_->init(env_.theme(), env_.resources(), host_->width(), host_->height());
  }

  // The picture starts with the options the configuration file holds; from
  // here on the menu says when they change.
  apply_settings();

  // Without a menu there is nobody to start the song: it starts right away.
  if (menu_ == nullptr) {
    if (!start_song(error)) return false;
  }
  return true;
}

int App::run() {
  // The renderer's vsync is not taken on this backend, so the frame rate is
  // limited here against an absolute deadline. Without it the frame time
  // jitters with how much each frame draws, and the notes read as teleporting.
  using clock = std::chrono::steady_clock;
  const auto frame = std::chrono::nanoseconds(16'666'667);  // 60 fps
  auto next = clock::now();
  while (tick()) {
    if (options_.headless) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      continue;
    }
    next += frame;
    if (next > clock::now()) {
      std::this_thread::sleep_until(next);
    } else {
      next = clock::now();  // a frame overran: re-align instead of catching up
    }
  }
  stop_song();
  worker_cancel_ = true;
  if (worker_.joinable()) worker_.join();
  if (host_) host_->shutdown();
  return 0;
}

bool App::tick() {
  if (host_) {
    // Returns false once the window was closed.
    if (!host_->poll(this, &App::input_thunk, &App::focus_lost_thunk, &App::focus_gained_thunk)) {
      return false;
    }
  }
  if (quit_) return false;

  env_.update();
  switch (state_) {
    case GameState::Menu:
      // The menu brings its own window.
      update_menu();
      break;
    case GameState::Loading:
      update_loading();
      break;
    case GameState::Countdown:
      update_countdown();
      break;
    case GameState::Playing:
      update_game();
      break;
    case GameState::Paused:
    case GameState::Results:
      // The picture stays frozen and the window is drawn over it. The clock
      // is the one from the moment it froze, so the judgement popup stops
      // fading and the frame rate stops counting.
      draw_game(frozen_song_now_, frozen_host_now_ns_);
      break;
  }
  // The screens draw into the environment, and the environment presents the
  // frame: no screen presents itself.
  env_.draw();
  env_.present();
  return true;
}

void App::update_menu() {
  if (menu_ == nullptr) return;
  if (menu_->quit_requested()) {
    quit_ = true;
    return;
  }
  if (menu_->settings_changed()) {
    // A slider, a checkbox or the language changed: the picture follows.
    menu_->clear_settings_changed();
    apply_settings();
  }
  if (menu_->keymap_changed()) {
    // The 3D console rebound a key. It counts from this frame on, once the
    // platform has taken the new binding; until then the old one is in force.
    std::string keymap_error;
    if (host_->set_keymap(menu_->keymap(), &keymap_error)) {
      menu_->accept_keymap();
    } else {
      std::fprintf(stderr, "keymap: %s\n", keymap_error.c_str());
      menu_->refuse_keymap(keymap_error);
    }
  }

  if (menu_->chime_requested()) {
    menu_->clear_chime_requested();
    if (ui_mixer_ != nullptr) ui_mixer_->trigger(chime_id_);
  }
  // The menu does not start the song; it says that the player went into the
  // screen, and the program loads what is in the drive.
  if (menu_->load_requested()) {
    menu_->clear_load_requested();
    begin_load();
  }
  // The player asked for a file outside the music directory: open the dialog.
  // The path comes back through import_dialog_cb and is acted on below.
  if (menu_->import_requested()) {
    menu_->clear_import_requested();
    const SDL_DialogFileFilter filters[2] = {
        {"osu! package", "osz"},
        {"audio", kImportAudioPattern},
    };
    SDL_ShowOpenFileDialog(&App::import_dialog_cb, this, host_->window(), filters, 2,
                           config_.menu.music_dir.c_str(), false);
  }
  // A path the dialog handed back: import it on the worker thread. An audio
  // file gets a chart made for it and is packaged as an .osz; an .osz is
  // copied in as it is.
  if (!import_path_.empty()) {
    const std::string path = std::move(import_path_);
    import_path_.clear();
    menu_->show_download(std::filesystem::path(path).filename().string(),
                         lower_extension(path) != ".osz");
    importing_ = true;
    load_error_.clear();
    load_cancelled_ = false;
    worker_cancel_ = false;
    worker_done_ = false;
    worker_progress_ = -1.0;
    {
      std::lock_guard<std::mutex> lock(worker_mutex_);
      worker_stage_.clear();
    }
    if (worker_.joinable()) worker_.join();
    worker_ = std::thread(&App::import_file, this, path);
    state_ = GameState::Loading;
  }
  // The window that said why nothing could be loaded is dismissed.
  if (menu_->cancel_requested()) {
    menu_->clear_cancel_requested();
    menu_->close_download();
  }
}

// --- the menu's own sound ---------------------------------------------------

void App::start_ui_audio() {
  if (ui_audio_ != nullptr || host_ == nullptr) return;
  ui_mixer_ = std::make_unique<Mixer>(kSampleRate, kChannels);
  chime_id_ = ui_mixer_->add_sample(chime_.data(), chime_.size());
  tick_id_ = ui_mixer_->add_sample(tick_.data(), tick_.size());
  ui_mixer_->set_master_gain(static_cast<float>(config_.menu.master_volume) / 100.0f);
  platform::AudioConfig audio_config;
  audio_config.sample_rate = kSampleRate;
  audio_config.channels = kChannels;
  audio_config.render = &render_audio;
  audio_config.ctx = ui_mixer_.get();
  audio_config.target = options_.target;
  std::string error;
  ui_audio_ = platform::make_audio_output(audio_config, options_.backend, &error);
  if (ui_audio_ == nullptr) {
    // No sound for the menu; nothing else changes.
    std::fprintf(stderr, "audio: the menu is silent: %s\n", error.c_str());
    ui_mixer_.reset();
  }
}

void App::stop_ui_audio() {
  if (ui_audio_ != nullptr) ui_audio_->stop();
  ui_audio_.reset();
  ui_mixer_.reset();
}

// --- loading a disk ---------------------------------------------------------

void App::begin_load() {
  const Disk* disk = menu_->selected_disk();
  if (disk == nullptr) {
    // Nothing in the drive: the built-in demo, which is already loaded.
    start_countdown();
    return;
  }
  menu_->show_download(disk->name, !disk->has_chart);
  load_error_.clear();
  load_cancelled_ = false;
  worker_cancel_ = false;
  worker_done_ = false;
  worker_progress_ = -1.0;
  {
    std::lock_guard<std::mutex> lock(worker_mutex_);
    worker_stage_.clear();
  }
  if (worker_.joinable()) worker_.join();
  worker_ = std::thread(&App::load_disk, this, *disk);
  state_ = GameState::Loading;
}

void App::load_disk(Disk disk) {
  // The worker's thread. It reads the configuration and writes what it made,
  // under the lock; it never touches the picture or the window.
  std::string error;
  ChartSource source;
  std::vector<float> music;
  std::string path = disk.path;
  const auto fail = [this, &error](const char* why) {
    std::lock_guard<std::mutex> lock(worker_mutex_);
    load_error_ = error.empty() ? std::string(why) : error;
    worker_done_ = true;
  };

  Config config = config_;
  if (options_.difficulty_given) config.generator.difficulty = options_.difficulty;
  if (!options_.generator.empty()) config.generator.backend = options_.generator;

  if (!disk.has_chart) {
    // No chart yet: ask the generator for one. It says how far it has got,
    // and can be told to stop.
    generator::Result result;
    generator::Watch watch;
    watch.progress = [this](double fraction, const std::string& stage) {
      worker_progress_ = fraction;
      std::lock_guard<std::mutex> lock(worker_mutex_);
      worker_stage_ = stage;
    };
    watch.cancel = &worker_cancel_;
    if (!generate_chart(config, disk.path, watch, &result, &error)) {
      fail("the chart could not be made");
      return;
    }
    if (worker_cancel_) {
      fail("cancelled");
      return;
    }
    if (result.osu.empty() && result.osz_path.empty()) {
      error = "the chart generator returned no beatmap";
      fail("the chart could not be made");
      return;
    }
    // The chart and the audio become one package where the audio was: the
    // audio lives in the package from here on.
    const std::filesystem::path osz =
        std::filesystem::path(disk.path).parent_path() / (disk.name + ".osz");
    const bool stored =
        !result.osz_path.empty()
            ? copy_file(result.osz_path, osz.string(), &error)
            : write_package(osz.string(), result.osu, "beatmap.osu",
                            result.audio_path.empty() ? disk.path : result.audio_path, &error);
    if (!stored) {
      fail("the package could not be written");
      return;
    }
    std::error_code removed;
    std::filesystem::remove(disk.path, removed);
    if (!result.osz_path.empty()) {
      // The package came from a backend that wrote it into a directory of
      // its own; now that it is copied, that directory goes too.
      const std::filesystem::path source(result.osz_path);
      std::filesystem::remove(source, removed);
      std::filesystem::remove(source.parent_path(), removed);
    }
    path = osz.string();
  }

  if (!load_package(config, path, &source, &music, &error)) {
    fail("the package could not be read");
    return;
  }
  if (worker_cancel_) {
    fail("cancelled");
    return;
  }
  std::lock_guard<std::mutex> lock(worker_mutex_);
  loaded_source_ = std::move(source);
  loaded_music_ = std::move(music);
  worker_done_ = true;
}

void SDLCALL App::import_dialog_cb(void* ctx, const char* const* files, int filter) {
  (void)filter;
  if (files == nullptr || files[0] == nullptr) return;
  // Runs on the main thread, while the menu is up; update_menu() reads it.
  static_cast<App*>(ctx)->import_path_ = files[0];
}

void App::import_file(std::string path) {
  // The worker's thread: bring a file from outside the music directory into
  // it. An .osz is copied; an audio file gets a chart made for it and is
  // packaged as an .osz where the audio now lives.
  std::string error;
  const auto fail = [this, &error](const char* why) {
    std::lock_guard<std::mutex> lock(worker_mutex_);
    load_error_ = error.empty() ? std::string(why) : error;
    worker_done_ = true;
  };

  const std::string ext = lower_extension(path);
  const std::filesystem::path src(path);
  const std::filesystem::path dir(config_.menu.music_dir);

  if (ext == ".osz") {
    // The game plays WAV and nothing else, and most beatmaps come with an
    // mp3 inside: the package is prepared first, which converts the audio
    // and puts it back together.
    std::string prepared;
    if (!prepare_package(src.string(), dir.string(), kSampleRate, &prepared, &error)) {
      fail("the package could not be prepared");
      return;
    }
    const std::filesystem::path dest = dir / src.filename();
    if (!copy_file(prepared, dest.string(), &error)) {
      fail("the package could not be copied");
      return;
    }
    if (prepared != src.string()) {
      std::error_code removed;
      std::filesystem::remove(prepared, removed);
    }
    std::lock_guard<std::mutex> lock(worker_mutex_);
    worker_done_ = true;
    return;
  }

  Config config = config_;
  if (options_.difficulty_given) config.generator.difficulty = options_.difficulty;
  if (!options_.generator.empty()) config.generator.backend = options_.generator;

  // A file picked from outside the music directory is copied in first, so
  // that the package it becomes lands where the library looks.
  std::string audio_path = src.string();
  if (std::filesystem::absolute(src).parent_path() != std::filesystem::absolute(dir)) {
    const std::filesystem::path copied = dir / src.filename();
    if (!copy_file(src.string(), copied.string(), &error)) {
      fail("the audio could not be copied");
      return;
    }
    audio_path = copied.string();
  }

  generator::Result result;
  generator::Watch watch;
  watch.progress = [this](double fraction, const std::string& stage) {
    worker_progress_ = fraction;
    std::lock_guard<std::mutex> lock(worker_mutex_);
    worker_stage_ = stage;
  };
  watch.cancel = &worker_cancel_;
  if (!generate_chart(config, audio_path, watch, &result, &error)) {
    fail("the chart could not be made");
    return;
  }
  if (worker_cancel_) {
    fail("cancelled");
    return;
  }
  if (result.osu.empty() && result.osz_path.empty()) {
    error = "the chart generator returned no beatmap";
    fail("the chart could not be made");
    return;
  }

  const std::filesystem::path osz =
      std::filesystem::path(audio_path).parent_path() /
      (std::filesystem::path(audio_path).stem().string() + ".osz");
  const bool stored =
      !result.osz_path.empty()
          ? copy_file(result.osz_path, osz.string(), &error)
          : write_package(osz.string(), result.osu, "beatmap.osu",
                          result.audio_path.empty() ? audio_path : result.audio_path, &error);
  if (!stored) {
    fail("the package could not be written");
    return;
  }
  std::error_code removed;
  std::filesystem::remove(audio_path, removed);
  if (!result.osz_path.empty()) {
    std::filesystem::remove(result.osz_path, removed);
    std::filesystem::remove(std::filesystem::path(result.osz_path).parent_path(), removed);
  }
  std::lock_guard<std::mutex> lock(worker_mutex_);
  worker_done_ = true;
}

void App::update_loading() {
  if (menu_->cancel_requested()) {
    menu_->clear_cancel_requested();
    load_cancelled_ = true;
    worker_cancel_ = true;
  }
  if (!worker_done_) {
    std::string stage;
    {
      std::lock_guard<std::mutex> lock(worker_mutex_);
      stage = worker_stage_;
    }
    menu_->set_download_progress(worker_progress_.load(), stage);
    return;
  }
  if (worker_.joinable()) worker_.join();
  menu_->refresh_disks();  // a package may have been made
  if (importing_) {
    // An import goes back to the library, which now shows the new disk. A
    // failure keeps the window with why; a cancel just closes it.
    importing_ = false;
    if (!load_error_.empty() && !load_cancelled_) {
      menu_->show_download_error(load_error_);
    } else {
      menu_->close_download();
    }
    state_ = GameState::Menu;
    return;
  }
  if (load_cancelled_) {
    menu_->close_download();
    state_ = GameState::Menu;
    return;
  }
  if (!load_error_.empty()) {
    // The window stays, and says why, until its button is pressed.
    menu_->show_download_error(load_error_);
    state_ = GameState::Menu;
    return;
  }
  chart_ = loaded_source_.chart;
  music_ = std::move(loaded_music_);
  print_chart_summary(chart_);
  start_countdown();
}

// --- the countdown ----------------------------------------------------------

void App::start_countdown() {
  menu_->close_download();
  const std::int64_t now = platform::host_now_ns();
  countdown_state_ = ViewState{};
  countdown_state_.chart = &blank_chart_;
  countdown_state_.score = &blank_score_;
  countdown_state_.results = &no_results_;
  countdown_state_.host_now_ns = now;
  view_->set_state(&countdown_state_);
  countdown_end_ns_ = now + 3'000'000'000;
  countdown_last_ = 0;
  view_->start_countdown(countdown_end_ns_);
  env_.set_screen(view_.get());
  env_.clear_modals();
  state_ = GameState::Countdown;
}

void App::update_countdown() {
  const std::int64_t now = platform::host_now_ns();
  countdown_state_.host_now_ns = now;
  const int left = static_cast<int>((countdown_end_ns_ - now + 999'999'999) / 1'000'000'000);
  if (left != countdown_last_ && left >= 1 && left <= 3) {
    countdown_last_ = left;
    if (ui_mixer_ != nullptr) ui_mixer_->trigger(tick_id_);
  }
  if (now < countdown_end_ns_) return;
  view_->stop_countdown();
  std::string error;
  if (!start_song(&error)) {
    std::fprintf(stderr, "audio: %s\n", error.c_str());
    return_to_menu();
  }
}

void App::update_game() {
  const std::int64_t host_now = platform::host_now_ns();
  song_->clock.update(audio_->clock());
  const SongTime song_now = song_->clock.now(host_now);

  // What the music is doing, for the sound of the keys: the key follows the
  // melody and the loudness of the song.
  if (view_ != nullptr) melody_.update(view_->spectrum());

  if (song_->clock.locked()) {
    while (script_next_ < script_.events().size() &&
           song_->clock.host_time_for(script_.events()[script_next_].time) <= host_now) {
      const InputRecord& record = script_.events()[script_next_++];
      press(record.lane, record.down, record.time);
    }
  }

  song_->session.advance(song_now);

  const std::vector<Judgement>& results = song_->session.judge().results();
  if (results.size() > song_->results_seen) {
    // What each new judgement means for the sound of the keys: a hold whose
    // head was hit is in progress until its tail is judged.
    for (; song_->results_seen < results.size(); ++song_->results_seen) {
      const Judgement& j = results[song_->results_seen];
      if (j.note >= song_->chart.notes.size()) continue;
      const bool hold_begun =
          !j.tail && j.grade != Grade::Miss && song_->chart.notes[j.note].is_hold();
      if (hold_begun) {
        song_->holds_in_progress.push_back(j.note);
      } else if (j.tail) {
        std::erase(song_->holds_in_progress, j.note);
      }
    }
    song_->last_judgement_ns = host_now;
    song_->has_judgement = true;
  }

  frozen_song_now_ = song_now;
  draw_game(song_now, platform::host_now_ns());

  const bool finished = song_->session.judge().finished() && song_now >= song_end_;
  const bool timed_out =
      options_.seconds > 0 && std::chrono::steady_clock::now() >= deadline_;
  if (!finished && !timed_out) return;

  if (finished) {
    print_result();
    last_score_ = song_->session.judge().score();
  }
  if (options_.headless) {
    // There is no menu to go back to.
    quit_ = true;
    return;
  }
  if (finished) {
    // The song is over: the result window sits over the frozen picture.
    show_results();
    return;
  }
  // The run was cut short: back to the menu, which is still there.
  return_to_menu();
}

void App::draw_game(SongTime song_now, std::int64_t host_now_ns) {
  if (view_ == nullptr || song_ == nullptr) return;
  ViewState& view_state = game_state_;
  view_state.chart = &song_->chart;
  view_state.score = &song_->session.judge().score();
  view_state.results = &song_->session.judge().results();
  view_state.clock = &song_->clock;
  view_state.audio_name = audio_ != nullptr ? audio_->name() : "";
  view_state.sample_rate = kSampleRate;
  // The picture behind the road reads the music at the song's position.
  view_state.music = music_.data();
  view_state.music_frames = music_.size();
  view_state.song_now = song_now;
  view_state.song_end = song_end_;
  view_state.host_now_ns = host_now_ns;
  view_state.lane_down = song_->lane_down;
  view_state.last_judgement_ns = song_->last_judgement_ns;
  view_state.has_judgement = song_->has_judgement;
  view_->set_state(&view_state);
}

void App::handle_input(const platform::InputEvent& event) {
  // A finger that slides across the edge of a lane makes a release and a
  // press for the playfield. Anywhere else that pair would look like a tap
  // to the menu or to the window over the game, so they never see it.
  if (event.slide && state_ != GameState::Playing) return;

  if (state_ == GameState::Menu || state_ == GameState::Loading) {
    // The menu is the screen that is up; it takes the input.
    env_.dispatch(event);
    return;
  }

  if (state_ == GameState::Countdown) {
    // Nothing is played yet. Escape goes back to the desk.
    if (event.key == SDLK_ESCAPE && event.down) {
      view_->stop_countdown();
      return_to_menu();
    }
    return;
  }

  if (state_ == GameState::Paused || state_ == GameState::Results) {
    // The window over the game takes the input.
    if (event.key == SDLK_ESCAPE && event.down) {
      if (state_ == GameState::Paused) {
        resume_song();
      } else {
        return_to_menu();
      }
      return;
    }
    env_.dispatch(event);
    if (overlay_ == nullptr) return;
    const int button = overlay_->pressed_button();
    if (button >= 0) {
      overlay_->clear_pressed_button();
      on_overlay_button(button);
    }
    return;
  }

  if (song_ == nullptr) return;

  if (event.lane < 0) {
    // Whatever is not a lane press belongs to the interface. Escape pauses the
    // song.
    if (event.key == SDLK_ESCAPE && event.down) pause_song();
    return;
  }
  // A key or a finger that went down on another screen (in the menu, or while
  // a window was over the game) sends its release here without its press. The
  // judge never saw the press, so the release is not part of this run and
  // must not reach the recording either.
  const bool held =
      event.lane < kGameLanes && song_->lane_down[static_cast<std::size_t>(event.lane)];
  if (!event.down && !held) return;
  // Judge by when the event happened, not by when this frame polled it.
  const SongTime at = song_->clock.at(event.event_ns);
  press(event.lane, event.down, at);

  const std::int64_t queued = event.recv_ns - event.event_ns;
  ++song_->input_events;
  song_->queue_sum_ns += queued;
  if (queued > song_->queue_max_ns) song_->queue_max_ns = queued;
}

void App::handle_focus_lost() {
  if (menu_) menu_->set_app_focused(false);
  if (state_ != GameState::Playing || song_ == nullptr) return;
  // Keys that were down when focus went away will never send their release.
  const SongTime now = song_->clock.now(platform::host_now_ns());
  for (int lane = 0; lane < kGameLanes; ++lane) {
    if (song_->lane_down[static_cast<std::size_t>(lane)]) press(lane, false, now);
  }
}

void App::handle_focus_gained() {
  if (menu_) menu_->set_app_focused(true);
}

bool App::start_song(std::string* error) {
  // One sound at a time: the song's mixer takes over from the menu's.
  stop_ui_audio();
  const MenuSettings& settings = config_.menu;
  // The command line wins over the configuration file.
  const double offset_ms =
      options_.offset_given ? options_.offset_ms : static_cast<double>(settings.offset_ms);
  std::printf("settings: speed %.2fx  offset %+.0f ms  volume %d/%d/%d  fps %s  notes %s\n",
              static_cast<double>(settings.scroll_speed), offset_ms, settings.master_volume,
              settings.music_volume, settings.hit_sound_volume,
              settings.show_fps ? "on" : "off", settings.notes.c_str());

  mixer_ = std::make_unique<Mixer>(kSampleRate, kChannels);
  mixer_->set_music(music_.data(), music_.size());
  // The keys live beside the mixer so that they can be panned per lane; the
  // music stays in the mixer and is mixed first.
  keys_ = std::make_unique<KeySound>(kSampleRate, kChannels, kGameLanes);
  keys_->set_press_sample(key_press_.data(), key_press_.size());
  keys_->set_end_sample(key_end_.data(), key_end_.size());
  if (!key_bright_.empty()) keys_->set_bright_sample(key_bright_.data(), key_bright_.size());
  const float master_gain = static_cast<float>(settings.master_volume) / 100.0f;
  mixer_->set_master_gain(master_gain);
  mixer_->set_music_gain(static_cast<float>(settings.music_volume) / 100.0f);
  keys_->set_master_gain(master_gain);
  keys_->set_gain(static_cast<float>(settings.hit_sound_volume) / 100.0f);

  // The clock is created with the calibration, because it is baked into the
  // clock when it locks onto the audio.
  song_ = std::make_unique<Song>(chart_, static_cast<SongTime>(offset_ms * 1000.0));

  platform::AudioConfig audio_config;
  audio_config.sample_rate = kSampleRate;
  audio_config.channels = kChannels;
  audio_config.render = &render_game_audio;
  game_audio_.mixer = mixer_.get();
  game_audio_.keys = keys_.get();
  audio_config.ctx = &game_audio_;
  audio_config.target = options_.target;
  audio_ = platform::make_audio_output(audio_config, options_.backend, error);
  if (audio_ == nullptr) {
    // No sound, no song: leave nothing behind that looks like one.
    song_.reset();
    mixer_.reset();
    keys_.reset();
    game_audio_ = {};
    return false;
  }
  std::printf("audio: %s at %d Hz\n", audio_->name(), kSampleRate);

  // A scripted run replaces the live input.
  if (options_.autoplay) {
    script_ = Replay::autoplay(chart_);
  } else if (!options_.replay_path.empty()) {
    script_ = Replay::load(options_.replay_path);
  }
  script_next_ = 0;

  song_end_ = chart_.last_time() + kMicrosPerSecond;
  deadline_ = std::chrono::steady_clock::now() + std::chrono::seconds(options_.seconds);
  // The playfield is the screen that is up, and nothing lies over it.
  env_.set_screen(view_.get());
  env_.clear_modals();
  state_ = GameState::Playing;
  return true;
}

void App::stop_song() {
  if (audio_ != nullptr) audio_->stop();
  audio_.reset();
  mixer_.reset();
  keys_.reset();
  game_audio_ = {};
  save_recording();
  song_.reset();
}

void App::save_recording() {
  if (song_ == nullptr || options_.record_path.empty()) return;
  song_->recording.save(options_.record_path);
  std::printf("recorded %zu inputs to %s\n", song_->recording.events().size(),
              options_.record_path.c_str());
}

void App::return_to_menu() {
  stop_song();
  if (menu_ == nullptr) {
    quit_ = true;
    return;
  }
  // The menu is the screen that is up, and nothing lies over it.
  env_.set_screen(menu_.get());
  env_.clear_modals();
  state_ = GameState::Menu;
  start_ui_audio();
}

void App::pause_song() {
  if (song_ == nullptr || audio_ == nullptr) return;
  // The audio stops, so the song stops with it. The mixer keeps its place, so
  // the music carries on from here when it comes back.
  audio_->stop();
  frozen_song_now_ = song_->clock.now(platform::host_now_ns());
  frozen_host_now_ns_ = platform::host_now_ns();
  paused_at_ = std::chrono::steady_clock::now();

  // A key that is let go of while the window is up sends its release to the
  // window, not to the song, and a key that stays down sends nothing when the
  // song comes back. So the song is told here that every key came up when it
  // paused: the judge, the recording and the picture then agree on what was
  // held.
  for (int lane = 0; lane < kGameLanes; ++lane) {
    if (song_->lane_down[static_cast<std::size_t>(lane)]) press(lane, false, frozen_song_now_);
  }

  if (overlay_ == nullptr) return;
  const overlay_text::Strings& strings = overlay_strings(config_);
  overlay_->set_title(strings.paused_title);
  overlay_->set_lines({strings.paused_line1, strings.paused_line2});
  overlay_->set_buttons({strings.resume, strings.restart, strings.main_menu});
  // The window lies over the frozen picture.
  env_.push_modal(overlay_.get());
  state_ = GameState::Paused;
}

void App::resume_song() {
  if (song_ == nullptr || audio_ == nullptr) return;
  // The song carries on from where the mixer left off. The clock follows the
  // audio again, which jumps it back to where the music is.
  deadline_ += std::chrono::steady_clock::now() - paused_at_;
  if (!audio_->start()) {
    std::fprintf(stderr, "audio: %s\n", audio_->last_error().c_str());
    return_to_menu();
    return;
  }
  // The window over the picture goes away.
  env_.pop_modal();
  state_ = GameState::Playing;
}

void App::show_results() {
  if (overlay_ == nullptr) return;
  if (audio_ != nullptr) audio_->stop();
  // The picture stops here: the clock stops with it.
  frozen_host_now_ns_ = platform::host_now_ns();

  char line[160];
  std::vector<std::string> lines;
  std::snprintf(line, sizeof(line), "score    %07d", last_score_.points);
  lines.push_back(line);
  std::snprintf(line, sizeof(line), "perfect  %d   great %d", last_score_.perfect,
                last_score_.great);
  lines.push_back(line);
  std::snprintf(line, sizeof(line), "good     %d   miss  %d", last_score_.good, last_score_.miss);
  lines.push_back(line);
  std::snprintf(line, sizeof(line), "max combo %d", last_score_.max_combo);
  lines.push_back(line);
  std::snprintf(line, sizeof(line), "mean offset %+.2f ms",
                static_cast<double>(last_score_.mean_delta) / 1000.0);
  lines.push_back(line);

  const overlay_text::Strings& strings = overlay_strings(config_);
  overlay_->set_title(strings.result_title);
  overlay_->set_lines(std::move(lines));
  overlay_->set_buttons({strings.play_again, strings.main_menu});
  // The window lies over the frozen picture.
  env_.push_modal(overlay_.get());
  state_ = GameState::Results;
}

void App::on_overlay_button(int index) {
  if (state_ == GameState::Paused) {
    if (index == 0) {
      resume_song();
      return;
    }
    if (index == 1) {
      // Start the song over.
      stop_song();
      std::string error;
      if (!start_song(&error)) {
        std::fprintf(stderr, "audio: %s\n", error.c_str());
        return_to_menu();
      }
      return;
    }
    return_to_menu();
    return;
  }
  if (state_ == GameState::Results) {
    if (index == 0) {
      // Play it again.
      stop_song();
      std::string error;
      if (!start_song(&error)) {
        std::fprintf(stderr, "audio: %s\n", error.c_str());
        return_to_menu();
      }
      return;
    }
    return_to_menu();
  }
}

void App::apply_settings() {
  const MenuSettings& settings = config_.menu;
  if (view_ != nullptr) {
    ViewSettings view_settings;
    view_settings.scroll_speed = settings.scroll_speed;
    view_settings.show_fps = settings.show_fps;
    view_settings.hide_notes = settings.notes == "hidden";
    // Either the configuration file or --debug turns the developer
    // information on.
    view_settings.debug = settings.debug || options_.debug;
    view_settings.language = settings.language;
    // How much of the picture behind the road is drawn.
    view_settings.quality = settings.quality;
    view_->set_settings(view_settings);
  }
  if (host_ != nullptr && settings.fullscreen != host_->fullscreen()) {
    if (!host_->set_fullscreen(settings.fullscreen)) {
      std::fprintf(stderr, "video: could not switch to %s\n",
                   settings.fullscreen ? "fullscreen" : "a window");
    }
  }
}

void App::press(int lane, bool down, SongTime at) {
  song_->session.push(InputRecord{at, lane, down});
  if (!options_.record_path.empty()) song_->recording.record(InputRecord{at, lane, down});
  if (keys_ != nullptr) {
    // The key follows the music: the pitch of the melody and the loudness of
    // the song, read off the spectrum the picture is already working out.
    const KeySound::Tone tone = melody_.tone();
    // And it plays the music: a piece of the song from this moment on, so
    // that the key sounds like the song itself.
    const KeySound::Sample sample =
        KeySound::sample_at(music_.data(), music_.size(), kSampleRate, at, kSamplerFrames);
    if (down) {
      keys_->press(lane, at, tone, sample);
    } else {
      keys_->release(lane, completes_hold(lane, at), at, tone);
    }
  }
  if (lane >= 0 && lane < kGameLanes) {
    song_->lane_down[static_cast<std::size_t>(lane)] = down;
  }
}

// Whether a release on `lane` at `at` carries a hold of that lane to its
// end: the hold is in progress and its end is within the good window.
bool App::completes_hold(int lane, SongTime at) const {
  if (song_ == nullptr) return false;
  const SongTime window = song_->session.judge().windows().good;
  for (const std::uint32_t index : song_->holds_in_progress) {
    const Note& note = song_->chart.notes[index];
    if (note.lane == lane && at >= note.end_time - window && at <= note.end_time + window) return true;
  }
  return false;
}

void App::print_result() const {
  const Score& score = song_->session.judge().score();
  std::printf("\n== result ==\n");
  std::printf("judged   %d / %d\n", score.judged, score.total);
  std::printf("perfect  %d   great %d   good %d   miss %d\n", score.perfect, score.great,
              score.good, score.miss);
  std::printf("score    %d   max combo %d\n", score.points, score.max_combo);
  std::printf("offset   mean %+.3f ms over %d hits\n",
              static_cast<double>(score.mean_delta) / 1000.0, score.hits);
  const ClockStats& stats = song_->clock.stats();
  std::printf("clock    %u samples, %u snaps, last error %+lld us\n", stats.samples, stats.snaps,
              static_cast<long long>(stats.last_error));
  if (song_->input_events > 0) {
    std::printf("input    %llu events, waited in queue mean %.3f ms, max %.3f ms\n",
                static_cast<unsigned long long>(song_->input_events),
                static_cast<double>(song_->queue_sum_ns) /
                    static_cast<double>(song_->input_events) / 1e6,
                static_cast<double>(song_->queue_max_ns) / 1e6);
  }
}

void App::input_thunk(void* ctx, const platform::InputEvent& event) {
  static_cast<App*>(ctx)->handle_input(event);
}

void App::focus_lost_thunk(void* ctx) { static_cast<App*>(ctx)->handle_focus_lost(); }

void App::focus_gained_thunk(void* ctx) { static_cast<App*>(ctx)->handle_focus_gained(); }

}  // namespace harker::app
