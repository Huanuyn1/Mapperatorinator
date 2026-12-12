// The playfield: the road, the notes and the heads-up display.
//
// It is a screen like the others: it draws into the frame it is given and
// reads nothing but the state the program hands it. The look is a vaporwave
// dusk: a striped sun at the far end of a road of glass, and behind it the
// picture of the music.
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "app/game/spectrum.hpp"
#include "app/game/visualizer.hpp"
#include "app/note_states.hpp"
#include "app/screen.hpp"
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
  // The decoded music (mono, at `sample_rate`), or null while nothing is
  // playing. The picture behind the road reads it at `song_now`.
  const float* music = nullptr;
  std::size_t music_frames = 0;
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
  // How much of the picture behind the road is drawn: 0 none, 1 light, 2 full.
  int quality = 1;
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

  // What the music is doing right now. The picture draws it, and the sound
  // of the keys follows it: the key plays the melody and keeps up with the
  // loudness of the song.
  const game::Spectrum& spectrum() const { return spectrum_; }

 private:
  // Bakes what does not change while a song plays: the faces of the notes,
  // the glow of the judgement line, the receptor's frame, the sun, the
  // vignette and the scanlines. All of them are textures, so that a frame is
  // textures, text and a few flat shapes, not thousands of triangles.
  void ensure_skin(Paint& paint, const Theme::Color::Vapor& v, const Theme::Layout::Game& g,
                   int canvas_height);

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
  // What the music is doing, and its picture.
  game::Spectrum spectrum_;
  game::Visualizer visualizer_;
  // The level the picture behind the road is drawn at: the setting, lowered
  // for good when the frame rate cannot keep up with it.
  int level_ = 1;
  int frames_drawn_ = 0;
  // The song of the last frame, to notice that another one has begun.
  const float* last_music_ = nullptr;
  SongTime last_song_now_ = 0;
  // The batches of a frame, kept so that a frame does not allocate.
  std::vector<SDL_Vertex> batch_a_;
  std::vector<SDL_Vertex> batch_b_;
  std::vector<SDL_Vertex> batch_c_;
  std::vector<SDL_Vertex> batch_d_;
  std::vector<SDL_Vertex> batch_e_;
  // The notes, as one atlas of four faces and four halos; the judgement
  // line's glow; the burst of a hit; the sun; the vignette; the scanlines.
  SDL_Texture* note_atlas_ = nullptr;
  SDL_Texture* judge_tex_ = nullptr;
  SDL_Texture* burst_tex_ = nullptr;
  SDL_Texture* sun_tex_ = nullptr;
  SDL_Texture* vignette_tex_ = nullptr;
  SDL_Texture* scan_tex_ = nullptr;
};

}  // namespace harker::app
