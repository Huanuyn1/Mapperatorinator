# 提示词：暂停/结算窗口的收尾 + 游戏画面拟物化

> 本文件整段复制给另一个编码代理即可。里面每条「项目现状」都标了文件路径和行号，可直接核对。
>
> **两件事，建议分两轮做：**
>
> 1. **第一轮（本文件第一部分）：** 暂停和结算窗口已经做完并提交了，但有三个没收尾的地方，其中一个是会烧 CPU 的真 bug。先做这个。
> 2. **第二轮：** 游戏画面的拟物化**已经有完整的提示词文档**，是 `docs/prompts/win98-game-skeuo-prompt.md`。那份文档的「项目现状」一节已按 2026-12-08 的呈现层重构更新过（新结构：Environment / Theme / Paint / Resources / Screen），行号以那版为准。

---

## 第一部分：暂停/结算窗口的收尾

### 已经做完的（提交 `b51b783`，不用重做）

- `App` 现在有四个屏：`enum class Screen { Menu, Playing, Paused, Results }`（`src/app/app.hpp` 的 `App::Screen`），一个主循环 `App::tick()` 按屏分发。
- 游戏中按 Esc → `App::pause_song()`（`src/app/app.cpp`）：停掉音频输出，混音器停在原地，画面冻住，弹出一个 Windows 98 的暂停窗口。
- 歌曲结束 → `App::show_results()`（`src/app/app.cpp`）：弹出一个成绩窗口，显示分数、四个判定数、最大连击、平均偏移，按钮是「再来一次 / 回主菜单」。
- 新增 `src/app/overlay.{hpp,cpp}`：暂停和结算共用的 98 风格模态窗口（标题栏、终端屏幕、按钮行）。
- 新增 `src/app/overlay_text.hpp`：暂停/结算窗口的中文文案。
- 素材目录的查找（原来在 `src/app/assets.{hpp,cpp}` 的 `asset_dir()`）现在住在 `src/app/resources.{hpp,cpp}` 的 `Resources::dir()`；`src/app/assets.{hpp,cpp}` 已删除。
- `View::draw()` 不再自己调 `SDL_RenderPresent`，改由 `App::tick()` 统一呈现（否则画在画面上的窗口会被冲掉）。

已验证（截图确认过）：暂停窗口的标题、正文、三个按钮都对；结算窗口的五行成绩和两个按钮都对；暂停时画面确实冻住（歌曲时间不变）；Esc 能从暂停恢复。

### 一、待修的问题

#### 1. ~~`--skip-menu` 时一局被切断，程序空转烧 CPU~~ —— **已修（2026-12-08 核实）**

原来 `App::update_game()` 的结尾是 `stop_song(); screen_ = Screen::Menu;`，而 `--skip-menu` 时没有建菜单（`if (host_ && !options_.skip_menu)`），`menu_` 是空的，于是主循环切到一个什么都不画的空转，`tick()` 一直返回 true。实测当时是 `user 48s / sys 35s`（CPU 100% 空转），85 秒后被外部弄掉。

**现在已经有 `App::return_to_menu()`**：`stop_song()` 之后 `if (menu_ == nullptr) { quit_ = true; return; }`。`update_game()` 的结尾、`handle_input` 的 Esc 分支、`on_overlay_button` 的三处都改成了它。

实测：`./build/harker --skip-menu --backend null --seconds 2` 2.6 秒正常退出，退出码 0。

**⚠️ 这个修复是夹在提交 `3346454`（标题写着「文档：各层的可移植性」）里的** —— 那次提交用 `git add -A` 把别的会话正在改的代码一起扫进去了，所以**按提交标题找会漏掉它**。查历史要用 `git log -S"return_to_menu" -- src/app/app.cpp`。

#### 2. 恢复播放只验证过 null 后端

`App::resume_song()`（`src/app/app.cpp:415`）靠 `audio_->stop()` / `audio_->start()` 实现暂停。三个后端都**能**在 stop 之后重新 start（`src/platform/linux/audio_pipewire.cpp` 重建 `pw_thread_loop` 和 stream，`src/platform/linux/audio_alsa.cpp` 重开设备，`src/platform/null/audio_null.cpp` 重启线程），但只在 **null** 后端上跑过。

要在真机上确认三件事：

- PipeWire 重新连上流之后，**延迟会不会变**（换了节点就变了）。`SongClock` 会因为误差超过 50 ms 而 snap（`core/song_clock.cpp` 的 `kSnapThreshold`），所以时间轴会自己对上，但设备延迟变了意味着玩家的手感变了。
- stop/start 边界上的**咔哒声**。
- snap 那一帧的判定：歌曲时间被拉到音乐的真实位置，这一帧里 `song_now` 的跳变会不会影响正在结算的音符。

设计上的取舍值得写进注释：现在的做法是「停设备」，混音器的位置不动，所以音乐从暂停处接着放（`Mixer::music_pos_` 在 `stop_song()` 之外不会被重置，只有 `set_music()` 会重置它，见 `src/core/mixer.cpp`）。另一种做法是让设备继续跑、混音器输出静音，那恢复时音乐会错位。

#### 3. 键盘操作没验证

暂停/结算窗口的键盘操作是 `Overlay::handle_event()`（`src/app/overlay.cpp`）：上下键移动焦点、回车/空格按下。**只用鼠标点过和用过 Esc，没试过上下键 + 回车。** 焦点框（`overlay.cpp` 里 `focus_` 那个分支）是画出来的，需要确认看得见、位置对。

另外「重新开始」和「再来一次」这两个按钮的路径（`App::on_overlay_button()`，`src/app/app.cpp`）也没点过。

### 二、改这几个地方时的硬约束

1. **不修改 `src/core/**`。** 判定语义不能变。
   （注意：`src/core/{chart,mixer}` 现在和最早那一版不一样了 —— `chart.cpp` 里多了 `select_columns` / `default_column_selection`（把谱面的列映射到 4 条虚拟轨），`mixer.{hpp,cpp}` 里多了 `set_music_gain` / `set_sample_gain`（分开的音乐/打击音音量）。这两处是更早的「菜单选项真正生效」那轮改的，不属于暂停这条线。**判定本身没动**：判定窗口、判定顺序、输入时间戳的处理都和 `6d4186b` 一样。）
2. **`ctest --test-dir build` 和 `ctest --test-dir build-core` 必须全绿。**
3. **`./build/harker --headless --autoplay --backend null` 必须能跑完。**
4. **改窗口里的中文文案，要重跑 `python3 tools/bake_font_atlas.py`。** 汉字图集只收录 `CJK_SOURCES`（`tools/bake_font_atlas.py:58`）里那两个文件出现过的字符。**图集里没有的字会被静默跳过**（`skeuo::Font::draw` 里 `if (index < 0) continue;`），画出来是残缺的——比如「已暂停」会只显示中间的「暂」字。
5. **汉字已经改成抗锯齿烘焙**（`tools/bake_font_atlas.py` 里 `bake_cjk()` 不再设 `draw.fontmode = "1"`）。**不要改回硬阈值**：14 像素的汉字笔画只有一像素宽，砍成一位深笔画就断了，整屏都认不出来。拉丁的像素字体保持硬边不变。
6. **窗口上的按钮标签用 `skeuo::color::kText`（深灰），不要用 `skeuo::term::kBright`（浅绿）。** 按钮是 98 风格的浅灰底，浅绿看不清——之前就是这么翻车的。

### 三、怎么验证这个窗口类的东西

这个仓库的 GUI 改动**不看截图等于没做**。可以用现成的一招：

```sh
# 截图（需要 X display）
WID=$(xwininfo -root -tree | grep -m1 '"harker"' | grep -o '0x[0-9a-f]*')
ffmpeg -y -f x11grab -video_size 1280x720 -i :0.0+320+200 -frames:v 1 /tmp/shot.png
```

注入按键可以用 XTEST（不需要额外装包，手写声明原型即可）：

```c
extern int XTestFakeKeyEvent(Display *, unsigned int, int, unsigned long);
/* gcc -o xinput xinput.c -lX11 -l:libXtst.so.6 */
```

**坑：机器上同时可能有好几个 harker 实例**，`xwininfo -name harker` 只会返回第一个，会截到旧实例的窗口。**按窗口 id 截**（`xwininfo -id 0x...`），或者先确认只有一个实例。

另外，歌曲结束弹结算窗口要等 25 秒（内置演示谱长 25 秒）。写一个只有几个音符的 `.osu` 谱面能让它 2 秒就结束。

---

## 第二部分：游戏画面拟物化

**这份提示词已经存在：`docs/prompts/win98-game-skeuo-prompt.md`（它的「项目现状」一节已按新的呈现层结构更新）。** 直接用它，那份文档已经把透视数学、输入的灭点射线法、性能预算（CRT overlay 预生成成贴图、每帧 1 次 draw call）都写清楚了。

### 那份文档和当前代码的偏差（要对着改）

1. **呈现的时机变了。** `View::draw()` 现在**不**调 `SDL_RenderPresent`，由 `App::tick()` 在整帧画完后统一呈现（为了让暂停/结算窗口能盖在画面上）。那份文档如果提到呈现相关的事，要按新的来。
2. **新增文件**：`src/app/overlay.{hpp,cpp}`、`src/app/overlay_text.hpp`。素材目录的查找现在在 `src/app/resources.{hpp,cpp}` 的 `Resources::dir()`（旧的 `src/app/assets.{hpp,cpp}` 已删）。另外整个呈现层又重构过一轮，见 `docs/presentation-api.md`。
3. **`tools/bake_font_atlas.py` 的 `CJK_SOURCES` 多了一个文件**，并且汉字改成了抗锯齿烘焙（见第一部分硬约束 4、5）。
4. **新增了一个 98 风格的模态窗口**，可以当参考：`src/app/overlay.cpp` 里的 `draw_window` / `draw_title_bar` / `draw_button` / `draw_terminal_screen` 是怎么用的，以及按钮文字该用什么颜色。

### 还没解决的问题（和拟物化直接相关）

> **「暂停时画面不是真冻结」那条已修**：现在暂停和结算都用冻结那一刻的时钟（`App::frozen_host_now_ns_`），
> 判定弹窗不再继续淡出、帧率不再乱跳。

- **游戏画面还是现代扁平霓虹**：`src/app/theme.hpp` 的 `Theme::game` 里那组颜色（`lane_even = {26,26,38}`、`note_even = {100,190,255}`…）和菜单的 98 银灰完全不是一回事；轨道是竖直的，所有音符一样大。
- **游戏 HUD 还是 SDL 内置的 8×8 debug 字体**（`src/app/paint.cpp` 的 `Paint::debug_text`，内部是 `SDL_RenderDebugText`），只支持 ASCII，所以**中文谱面标题在游戏里显示不出来**（菜单里能显示）。要换成 `src/app/font.hpp` 的 `Font`（`Frame::resources` 里已经备好了 mono/bold/regular 三张脸）。
- **HUD 上是给开发者看的东西**：音频后端名、时钟误差、采样数、snaps 次数（`src/app/view.cpp` 的 HUD 段）。玩家要的是分数、连击、准度。建议加一个 debug 开关，开发信息挪到 `--debug` 后面去。
- ~~**调色板没有共用**~~ —— **已做**：所有颜色现在都在 `src/app/theme.hpp` 的 `Theme` 里（`surface` / `terminal` / `lane` / `game` / `grade` 五组），菜单、游戏画面、3D 视图都从那里读。

### 一个可能的取舍

`docs/prompts/win98-game-skeuo-prompt.md` 的方向是「游戏画面也做成 98 风格的 CRT 磷光终端」。但音游的轨道和音符是**每一帧都在动**的东西，把它们画成 98 风格的窗口会牺牲可读性——判定线附近正是玩家最需要看清的地方。

另一个方向是：**保留扁平的轨道和音符，但把周围的框、HUD、结算这些"壳"做成 98 风格**，并且把 HUD 的字体换掉。这样菜单、游戏、结算三者是同一套视觉语言，但玩法区域仍然清晰。

这两条路都成立，取决于你想要哪种"拟物"。**这是需要人来拍板的，不是编码代理该自己定的。**
