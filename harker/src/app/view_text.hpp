#pragma once

namespace harker::app::view_text {

// The words of the game screen, in each language.
//
// They live in their own file so that the font atlas baker finds every
// Chinese character the program draws; see tools/bake_font_atlas.py. A
// character that is not in the atlas is not drawn at all, so a new word here
// means a new bake.
//
// The song title is not here: it comes from the chart, and a chart may name
// its song in any language. Only the characters of this file are baked.
struct Strings {
  // The score block in the panel.
  const char* score;
  const char* combo;
  const char* max_combo;
  const char* accuracy;
  // The four kinds of judgement, in the block and in the popup.
  const char* perfect;
  const char* great;
  const char* good;
  const char* miss;
};

inline constexpr Strings kEnglish = {
    "SCORE",
    "COMBO",
    "MAX",
    "ACC",
    "PERFECT",
    "GREAT",
    "GOOD",
    "MISS",
};

inline constexpr Strings kChinese = {
    "分数",
    "连击",
    "最高连击",
    "准确率",
    "完美",
    "优秀",
    "良好",
    "漏击",
};

}  // namespace harker::app::view_text
