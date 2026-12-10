// The playfield: the lanes, the notes and the heads-up display.
//
// It is a screen like the others: it draws into the frame it is given and
// reads nothing but the state the program hands it. The look is flat colour
// and hard edges: solid notes, a 1px judgement line, one accent.
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "app/note_states.hpp"
#include "app/screen.hpp"
#include "app/ui/term.hpp"
#include "core/chart.hpp"
#include "core/judge.hpp"
#include "core/song_clock.hpp"
#include "core/time.hpp"

namespace harker::app {

// Everything the picture needs for one frame.
struct ViewState {
  const Chart* chart = nullptr;
  const Score* score = nullptr;
  const std::vector<Judgement>* results = nullptr;  // the judge's results so far
  const SongClock* clock = nullptr;
  const char* audio_name = "";
  int sample_rate = 48000;
  SongTime song_now = 0;
  SongTime song_end = 0;
  std::int64_t host_now_ns = 0;
  // Which of the game's virtual lanes are held down. Only for the picture.
  std::array<bool, kGameLanes> lane_down = {};
  // When the most recent judgement was made.
  std::int64_t last_judgement_ns = 0;
  bool has_judgement = false;
};

// What the player can change about the playfield.
struct ViewSettings {
  // How fast the notes fall. 1.0 is the default speed.
  float scroll_speed = 1.0f;
  // Whether the frame rate is shown.
  bool show_fps = false;
  // Whether the notes are drawn. With them hidden the player only sees the
  // judgement line and has to follow the music.
  bool hide_notes = false;
  // Whether the game screen shows what a developer wants to see: the audio
  // backend, the clock, the number of drawing calls. Off for the player.
  bool debug = false;
  // The language of the words on the screen: "english" or "chinese". It
  // follows the language of the menu.
  std::string language = "english";
};

class View : public Screen {
 public:
  View() = default;
  ~View();

  // Replaces the settings, e.g. after they were changed in the menu.
  void set_settings(const ViewSettings& settings);
  // The state of the frame that is drawn. The program fills it in before the
  // frame is drawn; while nothing is playing it is null and nothing is drawn.
  void set_state(const ViewState* state);

  void draw(Frame& frame) override;

  // Counts down to the start of the song: a number over the empty playfield,
  // until `end_ns` on the program's clock.
  void start_countdown(std::int64_t end_ns);
  void stop_countdown();

 private:
  // Builds the skin once: the note atlas, the judgement line's glow, and the
  // receptor's rounded frame. All of them are baked textures, so that the
  // picture is textures and text, not per-frame triangles.
  void ensure_skin(Paint& paint, const Theme::Color& c, const Theme::Color::Term& tc);

  ViewSettings settings_;
  const ViewState* state_ = nullptr;
  // The frame rate, smoothed over the last frames.
  float fps_ = 0.0f;
  std::int64_t last_frame_ns_ = 0;
  bool counting_ = false;
  std::int64_t countdown_end_ns_ = 0;
  // What is known about every note of the chart. Worked out again from the
  // judgements every frame; kept here only so that the lists do not have to
  // be allocated again every frame.
  NoteStates note_states_;
  // The static backdrop (grid and glows), drawn once into a texture.
  ui::Backdrop backdrop_;
  // The notes, as one atlas of four faces; the judgement line's glow; and the
  // receptor's rounded frame (white, tinted per lane).
  SDL_Texture* note_atlas_ = nullptr;
  SDL_Texture* judge_tex_ = nullptr;
  SDL_Texture* receptor_tex_ = nullptr;
};

}  // namespace harker::app
