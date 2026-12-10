#pragma once

namespace harker::app::overlay_text {

// The words of the pause and result windows, in each language.
//
// They live in their own file so that the font atlas baker finds every
// Chinese character the program draws; see tools/bake_font_atlas.py. A
// character that is not in the atlas is not drawn at all, so a new word here
// means a new bake.
struct Strings {
  const char* paused_title;
  const char* paused_line1;
  const char* paused_line2;
  const char* resume;
  const char* restart;
  const char* main_menu;

  const char* result_title;
  const char* play_again;
};

inline constexpr Strings kEnglish = {
    "Paused",
    "The song is waiting.",
    "Esc carries on.",
    "Resume",
    "Restart",
    "Main menu",

    "Result",
    "Play again",
};

inline constexpr Strings kChinese = {
    "已暂停",
    "歌曲停在这里。",
    "按 Esc 继续。",
    "继续",
    "重新开始",
    "回主菜单",

    "成绩",
    "再来一次",
};

}  // namespace harker::app::overlay_text
