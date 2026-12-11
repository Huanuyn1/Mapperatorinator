#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <string>
#include <vector>

#include "app/chart_source.hpp"
#include "app/config.hpp"
#include "app/environment.hpp"
#include "app/menu/menu.hpp"
#include "app/overlay/overlay.hpp"
#include "app/game/view.hpp"
#include "app/key_sound.hpp"
#include "core/chart.hpp"
#include "core/judge.hpp"
#include "core/mixer.hpp"
#include "core/replay.hpp"
#include "core/session.hpp"
#include "core/song_clock.hpp"
#include "platform/audio_output.hpp"
#include "platform/desktop/sdl_host.hpp"

namespace harker::app {

// What the song's audio callback mixes: the music from the Mixer, then the
// keys on top of it.
struct GameAudioContext {
  Mixer* mixer = nullptr;
  KeySound* keys = nullptr;
};

// The whole program: one window, one loop, and the screens it shows.
//
// The menu and the game are two screens of one program, not two programs.
// The menu says "play" and the program starts the song; the song ends and the
// program goes back to the menu. The settings the menu changes are the
// settings the game runs with.
//
// The judge is not here: it lives in src/core and only ever sees inputs with
// the song time they happened at.
class App {
 public:
  // What the program is doing: in the menu, playing, paused, or showing the
  // result. This is the game's state, not a screen of the picture: the
  // screens themselves are the `Screen` interface in screen.hpp, and the
  // picture's stack of them lives in the Environment.
  enum class GameState { Menu, Loading, Countdown, Playing, Paused, Results };

  struct Options {
    std::string chart_path;      // empty: the built-in demo chart
    std::string audio_path;      // play this audio; with no chart, one is generated for it
    bool generate_only = false;  // write the generated chart to generate_path and exit
    std::string generate_path;
    std::string backend = "auto";
    std::string target;          // audio device or PipeWire node
    std::string replay_path;     // play a recorded input stream instead of live input
    std::string record_path;     // write the inputs of this run to a file
    std::string config_path = kConfigPath;
    bool autoplay = false;       // a bot presses every note exactly on time
    bool headless = false;       // no window; needs --autoplay or --replay
    bool skip_menu = false;      // start the game right away, without the menu
    bool debug = false;          // show what the picture is doing: audio, clock, draw calls
    int seconds = 0;             // stop after this long; 0: when the chart ends
    double offset_ms = 0.0;      // output latency the audio backend does not know about
    bool offset_given = false;   // whether --offset-ms was given; it wins over the file
    double difficulty = 0.0;     // the star rating a generated chart should aim for
    bool difficulty_given = false;  // whether --difficulty was given; it wins over the file
    std::string generator;       // the chart generator to use; empty: the configuration file
  };

  // Reads the configuration, loads the chart and opens the window. `error`
  // says what went wrong.
  bool init(const Options& options, std::string* error);

  // Runs until the player quits. Returns the exit code.
  int run();

 private:
  // The state of the song that is playing. It exists only while the game is
  // on screen.
  struct Song {
    Chart chart;
    Session session;
    SongClock clock;
    std::array<bool, kGameLanes> lane_down = {};
    std::size_t results_seen = 0;
    std::int64_t last_judgement_ns = 0;
    bool has_judgement = false;
    Replay recording;
    // For the sound of the keys only: what the judge has decided about each
    // note so far. 0 still to be judged, 1 a hold whose head was hit and
    // whose tail is not judged yet, 2 over.
    std::vector<std::uint8_t> note_sound;
    // The holds in progress, as indices into the chart's notes.
    std::vector<std::uint32_t> holds_in_progress;
    // How long inputs waited in the system queue before this process saw them.
    std::uint64_t input_events = 0;
    std::int64_t queue_sum_ns = 0;
    std::int64_t queue_max_ns = 0;

    Song(const Chart& c, SongTime offset)
        : chart(c),
          // A lenient judgement window, widened from the core default so the
          // game is playable while the feel is being tuned. The core itself is
          // untouched: these numbers are passed in.
          session(c, JudgeWindows{millis(50), millis(100), millis(200), millis(100)}),
          clock(offset) {}
  };

  // One frame: take the events, update the screen that is up, draw it.
  // Returns false when the program should stop.
  bool tick();
  void update_menu();
  void update_game();
  void update_loading();
  void update_countdown();

  // The sound of the menu's own: the chime of going into the screen, and
  // the tick of the countdown. It is not the song's mixer.
  void start_ui_audio();
  void stop_ui_audio();
  // What the player went into the screen for: the disk in the drive, or the
  // built-in demo when the drive is empty.
  void begin_load();
  // Runs on the worker's thread.
  void load_disk(Disk disk);
  // Copies a file the player picked outside the music directory into it, or
  // makes a chart for an audio file and packages it there. Runs on the
  // worker's thread.
  void import_file(std::string path);
  // The three seconds before the song starts.
  void start_countdown();

  // Where an input event goes: to the menu or to the song.
  void handle_input(const platform::InputEvent& event);
  void handle_focus_lost();
  void handle_focus_gained();
  // A lane press or release, on its way to the judge.
  void press(int lane, bool down, SongTime at);
  // Whether a press on `lane` at `at` lands on a note that is still to be
  // judged, and whether a release carries a hold to its end. They only
  // decide how the key sounds; the judge alone decides what was hit.
  bool lands_on_note(int lane, SongTime at) const;
  bool completes_hold(int lane, SongTime at) const;

  // Pauses the song: the audio stops and the picture freezes. The song
  // carries on from where it was when it comes back.
  void pause_song();
  void resume_song();
  // Shows what the run scored, over the frozen picture.
  void show_results();
  // A button of the pause or result window was pressed.
  void on_overlay_button(int index);

  // Starts and stops the song and the audio.
  bool start_song(std::string* error);
  void stop_song();
  // Leaves the game for the menu. Without a menu (headless, --skip-menu)
  // there is nothing to go back to, so the program ends instead of sitting
  // on a screen that draws nothing.
  void return_to_menu();
  // Writes the recorded inputs to the file, if there are any.
  void save_recording();
  // Draws the playfield at `song_now`, with the clock at `host_now_ns`.
  void draw_game(SongTime song_now, std::int64_t host_now_ns);
  // Puts the settings the menu changed into the picture, the sound and the
  // clock.
  void apply_settings();
  // Prints what the run scored.
  void print_result() const;

  // The window system calls these; they forward to the methods above.
  static void input_thunk(void* ctx, const platform::InputEvent& event);
  static void focus_lost_thunk(void* ctx);
  static void focus_gained_thunk(void* ctx);
  // The file dialog hands the picked path back here, on the main thread.
  static void SDLCALL import_dialog_cb(void* ctx, const char* const* files, int filter);

  Options options_;
  Config config_;
  // The environment the screens are drawn in.
  Environment env_;
  std::unique_ptr<platform::SdlHost> host_;
  std::unique_ptr<View> view_;
  std::unique_ptr<Menu> menu_;
  // The window over the game: the pause window and the result window.
  std::unique_ptr<Overlay> overlay_;
  GameState state_ = GameState::Menu;
  bool quit_ = false;

  // The chart, already mapped onto the game's four lanes.
  Chart chart_;
  // The music and the two key sounds, prepared before the song starts.
  std::vector<float> music_;
  std::vector<float> key_press_;
  std::vector<float> key_hit_;

  // The menu's own sound.
  std::vector<float> chime_;
  std::vector<float> tick_;
  std::unique_ptr<Mixer> ui_mixer_;
  std::unique_ptr<platform::AudioOutput> ui_audio_;
  int chime_id_ = 0;
  int tick_id_ = 0;

  // The thread that reads a package or asks the generator for a chart, and
  // what it hands back. The thread writes these; the main thread reads them
  // once it has joined.
  std::thread worker_;
  std::atomic<bool> worker_done_{false};
  std::atomic<bool> worker_cancel_{false};
  std::atomic<double> worker_progress_{-1.0};
  std::mutex worker_mutex_;  // guards the three below
  std::string worker_stage_;
  ChartSource loaded_source_;
  std::vector<float> loaded_music_;
  std::string load_error_;
  bool load_cancelled_ = false;
  // A file the player picked outside the music directory, waiting to be
  // imported. The dialog callback writes it; the main loop reads and clears
  // it. `importing_` tells update_loading() that the worker that just
  // finished was an import, which returns to the menu instead of playing.
  std::string import_path_;
  bool importing_ = false;

  // The countdown: an empty playfield with a number over it.
  std::int64_t countdown_end_ns_ = 0;
  int countdown_last_ = 0;
  ViewState countdown_state_;
  Chart blank_chart_;
  Score blank_score_;
  std::vector<Judgement> no_results_;

  // The song and the sound, alive while the game is on screen.
  std::unique_ptr<Song> song_;
  std::unique_ptr<Mixer> mixer_;
  // The keys, panned per lane and mixed on top of the music.
  std::unique_ptr<KeySound> keys_;
  // The callback's context; the pointers are set before the stream starts.
  GameAudioContext game_audio_;
  std::unique_ptr<platform::AudioOutput> audio_;
  // A scripted run replaces the live input.
  Replay script_;
  std::size_t script_next_ = 0;
  SongTime song_end_ = 0;
  // Where the song was when it was paused or when it ended.
  SongTime frozen_song_now_ = 0;
  // The clock at that moment. The picture is frozen: the judgement popup
  // stops fading and the frame rate stops counting.
  std::int64_t frozen_host_now_ns_ = 0;
  // What the last run scored.
  Score last_score_ = {};
  // The state of the frame that is drawn. It lives here because the screen
  // that draws it is not the one that fills it in.
  ViewState game_state_ = {};
  std::chrono::steady_clock::time_point deadline_ = {};
  // When the song was paused, so that the time spent paused does not count
  // against the deadline.
  std::chrono::steady_clock::time_point paused_at_ = {};
};

}  // namespace harker::app
