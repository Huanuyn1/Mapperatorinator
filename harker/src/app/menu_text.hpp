#pragma once

namespace harker::app::text {

// Every piece of text the menu draws, in each language. The menu reads one of
// these and never has a string of its own, so a new language is one more
// table here.
//
// After adding Chinese text, run tools/bake_font_atlas.py: it bakes every
// non-ASCII character found in this file into the Chinese glyph atlas.
struct Strings {
  const char* title;
  const char* item_play;
  const char* item_options;
  const char* item_library;
  const char* item_quit;
  const char* version;
  const char* back;

  // The options page.
  const char* options_title;
  const char* slider_labels[5];
  const char* fullscreen;
  const char* show_fps;
  const char* notes;
  const char* notes_normal;
  const char* notes_hidden;
  const char* language;
  const char* language_english;
  const char* language_chinese;
  const char* button_key_bindings;
  const char* button_restore;
  const char* button_calibrate;
  const char* save_failed;

  // The note over a page, and the one Calibrate Offset shows.
  const char* message_line1;
  const char* message_line2;
  const char* button_ok;
  const char* drive_empty_line1;
  const char* drive_empty_line2;

  // The library of floppy disks.
  const char* library_title;
  const char* disk_prev;
  const char* disk_next;
  const char* disk_erase;
  const char* disk_delete;
  const char* disk_confirm;
  const char* disk_none;
  const char* disk_import;

  // The key bindings.
  const char* keys_title;
  const char* keys_hint;
  const char* keys_waiting;
  const char* bind_refused;

  // The page that says what is being loaded or made.
  const char* download_loading;
  const char* download_generating;
  const char* download_cancel;
  const char* download_back;
};

inline constexpr Strings kEnglish = {
    "HARKER",
    "PLAY",
    "OPTIONS",
    "LIBRARY",
    "QUIT",
    "1.0",
    "BACK",

    "OPTIONS",
    {"MASTER VOLUME", "MUSIC VOLUME", "HIT SOUND VOLUME", "SCROLL SPEED", "OFFSET CALIBRATION"},
    "FULLSCREEN",
    "SHOW FPS",
    "NOTES",
    "NORMAL",
    "HIDDEN",
    "LANGUAGE",
    "ENGLISH",
    "CHINESE",
    "KEY BINDINGS",
    "RESTORE DEFAULTS",
    "CALIBRATE OFFSET",
    "could not save the configuration",

    "offset calibration is not available",
    "in this demo.",
    "OK",
    "the drive is empty",
    "pick a floppy from the rack first",

    "LIBRARY",
    "PREV",
    "NEXT",
    "ERASE",
    "DELETE",
    "AGAIN TO DELETE",
    "no disks in the music directory",
    "IMPORT",

    "KEY BINDINGS",
    "tap a key cap, then press the key",
    "press a key",
    "every lane needs a key",

    "LOADING",
    "GENERATING",
    "CANCEL",
    "BACK",
};

inline constexpr Strings kChinese = {
    "HARKER",
    "开始",
    "选项",
    "软盘库",
    "退出",
    "1.0",
    "返回",

    "选项",
    {"主音量", "音乐音量", "打击音音量", "下落速度", "偏移校准"},
    "全屏",
    "显示帧率",
    "音符",
    "正常",
    "隐藏",
    "语言",
    "ENGLISH",
    "中文",
    "键位绑定",
    "恢复默认",
    "校准偏移",
    "配置没能写入文件",

    "偏移校准暂不可用",
    "（演示版）",
    "确定",
    "驱动器是空的",
    "先到软盘架选一张软盘",

    "软盘库",
    "上一列",
    "下一列",
    "抹去",
    "删除",
    "再点一次删除",
    "音乐目录里没有软盘",
    "导入",

    "键位绑定",
    "点一个键帽，再按下要绑的键",
    "按一个键",
    "每条轨道都要留一个键",

    "正在载入",
    "正在生成铺面",
    "取消",
    "返回",
};

}  // namespace harker::app::text
