# 提示词：给 MiniMax 编码代理 —— 游戏画面拟物化 + 透视下落

> 本文件整段复制给 MiniMax 即可。里面每条「项目现状」都标注了文件路径和行号，可直接核对。
>
> **注意**：本提示词基于**当前代码**写。仓库里 `docs/prompts/win98-menu-prompt.md` 描述的方案与实际实现已经分岔（实际复用了 `InputEvent`、控件是字符画的、菜单是终端风格）。**以本文件为准。**
>
> **2026-12-08 更新**：表现层已经重构过一轮（`src/app/` 收进了 Environment / Theme / Paint / Resources / Screen 六个新文件）。本文件的「项目现状」「文件落点」「实施顺序」「验收标准」按新结构改过了；**「硬约束」和「验收」的实质内容没有变**，它们跟结构怎么拆无关。行号以新结构为准。
>
> 本文件同时包含两件事：① 把游戏画面改成与启动页同一套 Win98 / 磷光终端风格；② 给下落画面加远近透视感。两者一起做，因为它们改的是同一段代码（轨道和音符的绘制）。

---

## 任务

把 harker 的**游戏画面**重做成和**启动菜单**同一套视觉语言：Win98 / 90 年代 CRT 显示器 + 磷光终端，并且让下落画面**有远近透视感**——轨道向上收窄汇聚到灭点，远处的音符随距离缩小。

现在这两部分是割裂的：

- **启动页**是 Win98 桌面：银灰窗框、两层 1px 斜角、硬阴影、渐变标题栏、壁纸、玻璃、CRT 内框，文字是烘焙好的 MS Sans Serif / Departure Mono 位图字体，终端内容用磷光绿 `#2bd866`。
- **游戏画面**是现代扁平霓虹：深蓝紫轨道 `#1a1a26`、蓝橙音符 `#64BEFF`/`#FFB45A`、近白判定线 `#EBEBF5`，**全部是 `Paint::fill` 的纯色矩形，一个斜角都没有**，HUD 用的是 SDL 内置 8×8 debug 字体（和菜单那套烘焙 atlas 根本不是一种字形），而且**所有音符一样大、轨道是竖直的**。

要做的：**游戏画面看起来像是"你正坐在一台大屁股显示器前面看它"**，并且和启动页、3D 绑键视图是同一套东西。

**关键前提**：拟物的零件其实**都已经备好了，只是没接到游戏上**——`skeuo` 里已经有斜角原语，`Theme::terminal` 里是那套磷光配色，`Paint` 里有渐变和几何，`assets/y2k/fonts/` 里的烘焙位图 atlas 也都在（`atlas-regular-11.png`、`atlas-bold-11.png`、`atlas-mono-11.png`、`atlas-cjk-14.png` 全部存在）。**不要另起一套风格，把它们接上。**

---

## 一、硬约束

1. **不新增任何构建依赖。** 只用已链接的 SDL3 核心 + 现有依赖。**禁止**引入 SDL3_ttf / SDL3_image / SDL3_gpu / 任何第三方库；禁止改 `cmake/Dependencies.cmake` 里 SDL3 的 FetchContent 段。
   → 字体用现有的位图 atlas；PNG 用 `SDL_LoadPNG`（**在 SDL 3.4.22 核心里**，`include/SDL3/SDL_surface.h:714`，实现 `src/video/SDL_stb.c:416`，不需要 SDL3_image）；梯形几何用 `Paint::geometry`（内部是 `SDL_RenderGeometry`，**在核心里**，`include/SDL3/SDL_render.h:2464`，支持逐顶点颜色和贴图坐标）。
2. **不修改 `src/core/**` 任何文件。**
3. **不改变判定语义。** 「同一份输入在任何机器上逐音符一致」是硬指标。透视改的是**画面几何和输入的坐标→轨道换算**，不是判定：判定只用 lane 整数和时间（`core/session.hpp:13-17` 的 `InputRecord{time, lane, down}`、`core/judge.cpp`）。回放/录制存的也是 lane 整数（`core/replay.cpp:18` 写的是 `time,lane,down`）。
4. **现有测试必须仍然通过**：`ctest --test-dir build` 和 `ctest --test-dir build-core` 全绿。**`tests/core_tests.cpp:225` 起的 `test_playfield_lane_geometry` 必须继续通过**（它断言了线性映射：530→1、640→2、750→3、859→3、0→0、1279→3）。
5. **`./build/harker --headless --autoplay --backend null` 必须仍能跑完。**
6. **必须能在老硬件上跑**（本项目适配范围含老机器和手机，见 `model-clever-nebula.md`）。**性能预算见第八节**——扫描线、玻璃、暗角这些**绝对不能每帧画几百次 draw call**；音符也**不能每个都调一次几何 API**。
7. **遵守 `docs/presentation-api.md` 第 11 节的硬规则**：不在画面里做判定；只读 `ViewState`；不改 `ViewState` 指向的对象（都是 const 指针）；`lane_down` 只用于显示。
8. **判定相关逻辑不许动**：`sync_results()`、`note_state_`、判定窗口常量、歌曲时钟。**只改"长什么样"和"怎么落到屏幕上"，不改"什么时候判"。**
9. **呈现层的三条规矩**（见 `docs/presentation-api.md` 第 1.1 节）：
   - 屏幕里不出现 `SDL_Render*`——要画就走 `Frame::paint`。
   - 屏幕里不出现字面量颜色——颜色一律来自 `Frame::theme`。
   - 屏幕不自己 `present`——只有 `Environment::present()` 呈现。
   改游戏画面时这三条要守住；**新增的颜色加到 `Theme` 里，不要在 `view.cpp` 里定义常量**。
10. 菜单文案要走现有的中英双语表（见第二节第 6 条），不要在代码里写字面量。

---

## 二、项目现状（已核实，可直接采信）

### 1. 呈现层现在长什么样

`src/app/` 现在分两层：**下面一层是环境**，**上面一层是屏幕**。

| 文件 | 职责 |
| --- | --- |
| `src/app/environment.hpp` `environment.cpp` | `Environment`：持有 renderer、画布尺寸、时钟、屏幕栈、主题、资源；**唯一 present 的地方** |
| `src/app/theme.hpp` `theme.cpp` | `Theme`：**所有颜色和共用尺寸的唯一真源**。五组：`surface`（`:25`）、`terminal`（`:48`）、`lane`（`:60`）、`game`（`:70`）、`grade`（`:84`），加一组 `metrics`（`:92`） |
| `src/app/paint.hpp` `paint.cpp` | `Paint`：**`SDL_Renderer` 的唯一入口**。原语：`clear` `fill` `frame` `ring` `gradient` `texture`×2 `geometry` `clip` `debug_text` |
| `src/app/resources.hpp` `resources.cpp` | `Resources`：**字体图集和贴图的唯一所有者**。`mono()`（`:34`）/`bold()`（`:36`）/`regular()`（`:38`）、`texture()`（`:43`）、`thumbnail()`（`:45`）、素材目录 `dir()`（`:50`） |
| `src/app/font.hpp` `font.cpp` | `Font`：一张烘焙位图字体（ASCII + 可选汉字）。**从 `skeuo` 里搬出来的**，`skeuo` 里已经没有它了 |
| `src/app/screen.hpp` | `Screen`（画 / 更新 / 收输入 / 是否模态）和 `Frame`（`paint` + `theme` + `resources` + `now_ns` + 宽高） |
| `src/app/skeuo.hpp` `skeuo.cpp` | Win98 **拟物复合件**：窗框、按钮、凹陷槽、终端屏、悬浮阴影、标题栏、控件。签名吃 `Paint&` 和 `Theme&` |
| `src/app/view.hpp` `view.cpp` | 屏幕之一：游戏画面 `View` |
| `src/app/menu.hpp` `menu.cpp` | 屏幕之一：启动菜单 `Menu` |
| `src/app/overlay.hpp` `overlay.cpp` | 屏幕之一：浮在游戏画面上的暂停/结算窗口 `Overlay`（模态） |
| `src/app/retro3d_view.hpp` `retro3d_view.cpp` | 屏幕之一：3D 绑键台 `Retro3DView` |

**规矩**（`docs/presentation-api.md` 第 1.1 节）：屏幕不碰 `SDL_Renderer*`、不用字面量颜色、不自己 present。`SDL_Render*` 现在只在 `paint.cpp` 里，`SDL_RenderPresent` 只在 `environment.cpp` 一处。

### 2. 游戏画面现在怎么画

`src/app/view.cpp`：

- `View` 是一个 `Screen`：`void draw(Frame& frame) override`（`view.cpp:64`）。它自己不持有 renderer、不加载任何东西：颜色从 `frame.theme.game` 拿，字体从 `frame.resources` 拿。
- 状态由程序填好：`void View::set_state(const ViewState* state)`，画的时候读 `state_`。
- **它已经在用共享的轨道几何**（`view.cpp:85`）：
  ```cpp
  const platform::Playfield field{frame.width, lanes};
  const float lane_width = platform::Playfield::kLaneWidth;
  const float field_width = field.field_width();
  const float field_x = field.field_x();
  ```
  `lanes = std::max(chart.lanes, 1)`（`view.cpp:84`），`frame.width` 是逻辑宽度 1280。**这是好消息：透视参数放进 `Playfield`，画面和输入就自动对齐。**
- 布局常量（`view.cpp:12-18`）：
  ```cpp
  constexpr float kLineY = 610.0f;
  constexpr float kNoteHeight = 26.0f;
  constexpr float kPixelsPerSecond = 720.0f;
  constexpr SongTime kDrawAhead = 1'200'000;   // 1.2 s
  constexpr SongTime kDrawBehind = 3'000'000;   // 3 s
  ```
- 已有 `settings_`（一个设置结构），含 `scroll_speed`（`view.cpp:92`：`pixels_per_second = kPixelsPerSecond * std::max(settings_.scroll_speed, 0.05f)`）和 `hide_notes`。
- **配色不在 `view.cpp` 里了**，在 `Theme::game`（`theme.hpp:70`）：`lane_even` `lane_odd` `lane_down` `separator` `judgment_line` `text` `text_dim` `note_even` `note_odd` `note_missed`。判定弹字的四色在 `Theme::grade`（`theme.hpp:84`）。
- 轨道（`view.cpp:96`）：**贯穿全屏高度的竖直矩形**，3 条 2px 竖直分隔线 + 最右一条。
- 判定线（`view.cpp:109`）：`paint.fill(SDL_FRect{field_x, kLineY, field_width, 4.0f}, g.judgment_line);`
- 音符（`view.cpp:118-135`）：
  ```cpp
  const float x = field_x + static_cast<float>(it->lane) * lane_width + 8.0f;
  const float w = lane_width - 16.0f;
  const float head_y =
      kLineY - static_cast<float>(it->time - state.song_now) * pixels_per_micro;
  if (it->is_hold()) {
    const float tail_y =
        kLineY - static_cast<float>(it->end_time - state.song_now) * pixels_per_micro;
    paint.fill(SDL_FRect{x + 12.0f, tail_y, w - 24.0f, head_y - tail_y}, dim(color, 0.55f));
  }
  paint.fill(SDL_FRect{x, head_y - kNoteHeight / 2.0f, w, kNoteHeight}, color);
  ```
  音符头是**以 head_y 为中心的纯色矩形**，长按条是纯色竖条。**没有透视，音符永远一样大。**
- 绘制窗口（`view.cpp:114-115`）：`window_start = song_now - kDrawBehind`（过去 3 s）到 `window_end = song_now + kDrawAhead`（未来 1.2 s）。
- 键名标签（`view.cpp:138`）、顶部进度条（`view.cpp:148`）、HUD（`view.cpp:155`）、判定弹字（`view.cpp:195`）。
- **HUD 用的是 `Paint::debug_text`（SDL 内置 8×8 点阵）**，不是烘焙字体。全文件没有一次 `SDL_RenderTexture`、没有斜角、没有渐变、没有几何。

### 3. 轨道几何与输入映射（两边必须一致）

`src/platform/playfield.hpp`（全文 34 行，**这次重构没动过，行号仍然准**）：
```cpp
struct Playfield {
  static constexpr float kLaneWidth = 110.0f;   // :12
  int width = 1280;  int lanes = 4;
  float field_x() const { return (width - kLaneWidth * lanes) / 2.0f; }   // :18
  float field_width() const { return kLaneWidth * lanes; }                 // :21
  int lane_at(float logical_x) const {                                     // :25
    if (lanes <= 0) return 0;
    const float lane = (logical_x - field_x()) / kLaneWidth;
    if (lane <= 0.0f) return 0;
    if (lane >= static_cast<float>(lanes) - 1.0f) return lanes - 1;
    return static_cast<int>(lane);
  }
};
```

**输入是逻辑像素**，分母是 110（不是轨道数），轨道数只用于两端夹取。

文件头的注释就是本任务的核心约束：
> The picture draws the lanes and the input code turns a touch into a lane number, so both have to agree on where a lane is. Otherwise a finger lands on a different lane than the one drawn under it.

输入链路（`src/platform/desktop/sdl_host.cpp`，**也没动过**）：
- `SdlHost::lane_at(float window_x)`（`:125-143`）：参数是**窗口比例 0..1**。自己算 letterbox 左右黑边比例 `bar`（窗口比逻辑比例更窄时才有左右边），把比例映射到 0..1，再乘逻辑宽度 1280 交给 `playfield_.lane_at(x * width_)`。
- 触摸：`sdl_host.cpp:181` `lane = lane_at(e.tfinger.x);` —— `e.tfinger.x` 是窗口归一化坐标。
- 鼠标：`sdl_host.cpp:233` `lane = lane_at(e.button.x / window_w);` —— `e.button.x` 是窗口像素。
- **两者都在 `SDL_ConvertEventToRenderCoordinates` 之前算 lane**（触摸的转换在 `:192`，鼠标的在 `:243`），代码里有注释说明：「The lane comes from the position as the window system reported it, before that position is converted for drawing.」
- 转换之后，`event.x` / `event.y` 是**逻辑像素**（`input.hpp:23-25`），供 UI 用。

### 4. 启动页现在怎么画（要向它看齐）

- `Theme::surface`（`theme.hpp:25`）：`background` `#c0c0c0`、`button_highlight` `#ffffff`、`button_face` `#dfdfdf`、`button_shadow` `#808080`、`window_frame` `#0a0a0a`、`dialog_blue` `#000080`、`dialog_blue_light` `#1084d0`、`dialog_gray` `#808080`、`dialog_gray_light` `#b5b5b5`、`text` `#222222`、`title_text` `#ffffff`、`black` `#000000`。
- `Theme::terminal`（`theme.hpp:48`）：
  ```cpp
  inline constexpr SDL_Color kBackground = {0x0a, 0x0e, 0x10, 255};
  inline constexpr SDL_Color kScanline   = {0x06, 0x09, 0x0a, 255};
  inline constexpr SDL_Color kText       = {0x2b, 0xd8, 0x66, 255};  // phosphor green
  inline constexpr SDL_Color kBright     = {0x8a, 0xff, 0xb4, 255};
  inline constexpr SDL_Color kDim        = {0x1b, 0x74, 0x3f, 255};
  inline constexpr SDL_Color kAccent     = {0x5c, 0xe1, 0xe6, 255};  // cyan, for values and keys
  inline constexpr SDL_Color kWarn       = {0xff, 0xb0, 0x00, 255};  // amber, for warnings
  ```
- `Theme::lane`（`theme.hpp:60`）：四个轨道色，青/洋红/黄/绿。
- `Theme::metrics`（`theme.hpp:92`）：`window_padding=3`、`title_bar_height=20`、`title_button_width=16`、`title_button_height=14`、`checkbox_size=13`、`radio_size=12`、`slider_track_height=4`、`slider_thumb_width=11`、`slider_thumb_height=21`、`label_spacing=6`。
- `skeuo` 的原语（`src/app/skeuo.hpp`）：
  - 基础：`contains`、`inset`、`draw_pixels`（图标的小图形）。
  - 拟物：`draw_window`、`draw_button`、`draw_field`、`draw_terminal_screen`、`draw_floating_shadow`。
  - 标题栏：`struct TitleBar { bar; minimize; maximize; close; }`、`title_bar(theme, window)`、`draw_title_bar(...)`、`draw_title_button(..., char which, bool pressed)`。
  - 控件（**目前无人调用**）：`draw_checkbox`、`draw_radio`、`draw_slider`、`slider_track`、`slider_thumb`。
  - **通用原语已经不在 `skeuo` 里了**：`fill` / `frame` / `ring` / `gradient` 都在 `Paint` 上（`paint.hpp:33-40`）。
- `draw_terminal_screen` 是「填 `Theme::terminal::background` + 每 3px 一条 `Theme::terminal::scanline`」——**它是填充不是叠加**，游戏画面底下有音符，**不能直接用**，要新写一个透明底的叠加版本（见第六节）。

### 5. 位图字体 atlas

`src/app/font_atlas_data.hpp`（由 `tools/bake_font_atlas.py` 生成，文件头写明不要手改；**namespace 现在是 `harker::app`，不再是 `harker::app::skeuo`**）：
```cpp
struct AtlasMetrics { int cell_w, cell_h, ascent, descent; unsigned char advance[95]; };
inline constexpr int kAtlasFirst = 0x20;   // :22
inline constexpr int kAtlasCount = 95;     // :23
inline constexpr int kAtlasColumns = 16;   // :24
inline constexpr AtlasMetrics kAtlasRegular = {...};  // :27
inline constexpr AtlasMetrics kAtlasBold    = {...};  // :39
inline constexpr AtlasMetrics kAtlasMono    = {...};  // :51（advance 全为 7，等宽）
struct CjkAtlas { int cell_w, cell_h, advance, columns; const char* chars; };  // :63-69
inline constexpr CjkAtlas kAtlasCjk = {14,14,14,16, "一上下不个中主乐会保偏…"};  // :71-72
```

**对应 PNG 全部存在**：
```
assets/y2k/fonts/ms-sans-serif/atlas-regular-11.png
assets/y2k/fonts/ms-sans-serif/atlas-bold-11.png
assets/y2k/fonts/departure-mono/atlas-mono-11.png
assets/y2k/fonts/cjk/atlas-cjk-14.png
```

atlas 是 16 列网格、白字透明底，运行时用 `SDL_SetTextureColorMod` 染色。**注意：`kAtlasRegular` 的度量在表里，但代码目前从没加载过 regular atlas**——你要用它就得自己写加载。

`Font::load` 的 CJK 参数就是为中文准备的：`kAtlasCjk.chars` 是字符表，`Font::measure`/`draw` 遇到非 ASCII 会走 CJK atlas。**这意味着游戏 HUD 可以显示中文谱面标题了**（现在用 debug 字体，中文全是空白）。

**加载由 `Resources` 统一做**（`resources.cpp` 的 `Resources::init`）：三张 atlas 各加载一次，`Resources::mono()` / `bold()` / `regular()` 拿到它们。**不要再在 `view.cpp` 里自己 `Font::load`。**

### 6. 素材路径

`src/app/resources.cpp` 的 `find_asset_dir()`：
```cpp
std::string find_asset_dir() {
  if (const char* env = std::getenv("HARKER_ASSETS"); env != nullptr && *env != '\0') return env;
#ifdef HARKER_ASSET_DIR
  if (fs::is_directory(HARKER_ASSET_DIR)) return HARKER_ASSET_DIR;
#endif
  if (const char* base = SDL_GetBasePath(); base != nullptr) {
    const fs::path candidate = fs::path(base) / "assets" / "y2k";
    if (fs::is_directory(candidate)) return candidate.string();
  }
  return {};
}
```
`Resources::dir()` 给出这个目录，`Resources::texture(path, smooth)` 和 `Resources::thumbnail(path, w, h)` 负责解码并缓存。

> **注意**：`src/app/assets.{hpp,cpp}` 已经删掉了（原来的 `asset_dir()` 住在那儿），现在在 `resources.cpp` 里。

### 7. 应用层与 3D 视图

- `src/app/app.hpp` `app.cpp` 是现在的应用外壳：`App::tick()` 按屏分发，`Environment` 负责画和呈现，`ViewState` 由 `App::game_state_` 填好后交给 `View::set_state()`。
- `src/app/retro3d*.cpp` 是已经做好的 3D 绑键视图，**和音符下落画面无关**，但它的 CRT 内框规格要和本任务的 CRT overlay 用同一组数字（见第六节）。
- `src/app/menu_text.hpp`：`namespace harker::app::text { struct Strings {...}; inline constexpr Strings kEnglish{...}; inline constexpr Strings kChinese{...}; }`。`struct Strings` 按窗口分组列出**所有**文案，中英各一份。**菜单里不允许出现任何字面量。** 加了中文必须重跑 `tools/bake_font_atlas.py`。

### 8. 3D 绑键视图的约定（要保持一致）

3D 视图给四条轨各分了一个颜色（`Theme::lane::colors`）：lane 0 青 `#00FFFF`、lane 1 洋红 `#FF00FF`、lane 2 黄 `#FFFF00`、lane 3 绿 `#00FF00`。

**游戏画面里的音符也应该用这四个颜色**（而不是现在的奇偶两色蓝/橙）。这样「你在 3D 视图里把某个键涂成绿色」和「游戏里第 4 条轨的音符是绿色的」是同一件事——**这套颜色必须定义一次、两处共用**，就是 `Theme::lane`。

---

## 三、透视：数学与参数

用「虚拟深度 + 针孔缩放」的经典做法，**不需要真的相机，也不需要任何新依赖**。

### 映射

```
depth  = (note.time - song_now) * pixels_per_second     // 判定线平面的虚拟距离（像素）
s      = cam / (cam + depth)                              // 缩放；depth = 0 时 s = 1
y      = horizon_y + (kJudgmentY - horizon_y) * s         // 屏幕 y
lane_w = kLaneWidth * s                                   // 该深度处的轨道宽
```

`pixels_per_second` 就是现有的 `kPixelsPerSecond * scroll_speed`（`view.cpp:92`）。

### 参数

| 参数 | 值 | 说明 |
| --- | --- | --- |
| `kJudgmentY` | **610** | 现在的 `kLineY`，要搬进 `Playfield` 成为唯一真源 |
| `kHorizonY` | **150** | 灭点（消失点）的高度 |
| `kCameraDistance` | **750** | 相机距离，越小透视越强 |
| `s` 下限 | **0.30** | 远处音符最小缩放，防止糊成一条线 |
| `s` 上限 | **1.30** | 判定线以下（已过去的音符、长按尾端）最大缩放 |

### 算出来的效果（scroll_speed = 1）

| 距判定线 | depth | s | 屏幕 y | 该处轨道宽 |
| --- | --- | --- | --- | --- |
| 0 s | 0 | 1.000 | 610 | 110 px |
| 0.2 s | 144 | 0.839 | 536 | 92 px |
| 0.6 s | 432 | 0.635 | 442 | 70 px |
| 1.2 s（= kDrawAhead） | 864 | 0.465 | 364 | 51 px |
| 2.0 s | 1440 | 0.342 | 308 | 38 px |

要点：
- 路面从判定线处的 **440 px 宽**收窄到灭点，1.2 秒后的音符只有 **47%** 大小。
- **上方 150..364 px 是空荡的远路面**——音符堆在近处，路面一直延伸到灭点。这个「空」是对的（就是公路的远端），**不要试图把音符铺满到屏幕顶**。
- `scroll_speed` 变大 → depth 变大 → 音符更远更小，符合直觉。
- 判定线以下（610..720）路面**向下变宽**：屏幕底沿处 s = 1.239，路面 x 范围 367..913。

### 这些参数放哪

**放进 `src/platform/playfield.hpp` 的 `Playfield`**，不要放在 `view.cpp` 的匿名命名空间里。理由：`playfield.hpp` 的文件头注释已经写明「画面和输入必须对同一套几何达成一致」，而 `view.cpp:85` 已经在用 `platform::Playfield` 了。参数一旦共用，透视和输入不可能对不上。

建议：

```cpp
struct Playfield {
  static constexpr float kLaneWidth = 110.0f;
  static constexpr float kJudgmentY = 610.0f;      // 判定线
  static constexpr float kHorizonY = 150.0f;        // 灭点高度
  static constexpr float kCameraDistance = 750.0f;  // 越小透视越强
  static constexpr float kMinScale = 0.30f;
  static constexpr float kMaxScale = 1.30f;

  int width = 1280;
  int lanes = 4;

  float field_x() const;
  float field_width() const;
  float vanishing_x() const { return static_cast<float>(width) * 0.5f; }

  // 深度处的缩放与屏幕 y
  float scale_at_depth(float depth) const {
    const float s = kCameraDistance / (kCameraDistance + depth);
    return std::clamp(s, kMinScale, kMaxScale);
  }
  float y_at_depth(float depth) const {
    return kHorizonY + (kJudgmentY - kHorizonY) * scale_at_depth(depth);
  }
  // 反解：屏幕 y → 深度
  float depth_at_y(float y) const;

  int lane_at(float logical_x) const;              // 判定线处的线性映射，语义不变
  int lane_at_point(float logical_x, float logical_y) const;   // 新增：灭点射线法
};
```

**`lane_at` 的现有语义一个字都不要改**（`tests/core_tests.cpp:225` 依赖它）。射线法另起 `lane_at_point`。

---

## 四、输入：灭点射线法

轨道收窄之后，「按到哪个轨道」必须跟着画面走，否则手指会落在画着别的轨道的格子里。

### 做法

灭点 `V = (vanishing_x(), kHorizonY)`。触点 `P = (logical_x, logical_y)`。射线 `V→P` 与判定线的交点决定轨道：

```
x_at_line = V.x + (P.x - V.x) * (kJudgmentY - kHorizonY) / (P.y - kHorizonY)
lane      = lane_at(x_at_line)          // 复用现有线性映射
```

性质：
- **在判定线处（`P.y == kJudgmentY`）结果与现有线性映射完全相同** → 现有手感不变，现有测试不变。
- **「按到你看到的音符」就是对的**：射线过灭点和该音符，落到判定线时正好是那条轨道。
- 音符实际所在的 364..610 区间，射线拉伸系数是 1.00~2.15，精度足够。

### 敏感度保护

靠近灭点时分母趋零，1 像素能差出一条轨道。规定**拉伸系数上限 3.0**，即 `P.y` 低于 `kHorizonY + (kJudgmentY - kHorizonY) / 3.0 = 303.3` 时按 303.3 处理。把误差锁死。

### 代码改动点

1. **`src/platform/desktop/sdl_host.cpp`**：`SdlHost::lane_at` 现在只收 x（`:125-143`），要能拿到逻辑 y。
   - 两条路都行：**(a)** 把 lane 的计算挪到 `SDL_ConvertEventToRenderCoordinates` 之后（`:192` / `:243` 已经在调，转换后 `e.tfinger.x/y`、`e.button.x/y` 都是逻辑像素）；**(b)** 扩展 `SdlHost::lane_at` 自己的 letterbox 数学到纵轴。
   - **要求 x 和 y 来自同一次换算**，并在代码注释里写明为什么（现在 `:176-177` 那条注释要更新）。
   - 注意 `SdlHost::lane_at` 里自己算的 letterbox 只处理**左右**黑边（窗口比逻辑比例更窄时）。若走 (a) 路线，SDL 的转换会同时处理上下黑边，**行为更准**，要说明这算不算行为变更。
2. **`src/platform/playfield.hpp`**：新增 `lane_at_point(x, y)`，内部做射线换算 + 系数钳制 + 复用 `lane_at`。
3. **抬起事件不重算轨道**，仍从 `finger_lane_` / `mouse_lane_` 里按 id 查回按下时的 lane（`:184-189` / `:236-241`）——这条别动。

---

## 五、透视下的画面规格

### 1. 路面 = 收窄的梯形

- **上半部分**：从判定线（满宽 440）收成一个灭点 `(field 中心, 150)` 的**三角形**。
- **下半部分**（判定线到屏幕底）：向下**变宽**的梯形，屏幕底沿处 x 范围 367..913。
- 用 `Paint::geometry` 画（内部是 `SDL_RenderGeometry`）。**灭点那一端的顶点颜色直接给背景色** → 路面自然淡入黑暗，不用做渐变。
- **轨道分隔线**：5 条射线（3 条内部分界 + 2 条外沿），从判定线上的近端点连到灭点，每条是一个**上窄下宽的细四边形**（宽 2px，向上收到 0）。不再是竖直的 `fill()`。
- 路面底色用 `Theme::terminal::background` 系；轨道按下时叠一层**极暗的绿光**（取代现在那层现代感的半透明蓝 `Theme::game::lane_down`）。

### 2. 音符 = 位置和尺寸都乘 s 的矩形

- 深度 `d = (note.time - song_now) * pixels_per_second`，`s = scale_at_depth(d)`。
- 屏幕 y = `y_at_depth(d)`（**不再是** `kLineY - (time - song_now) * pixels_per_micro`）。
- 宽度 = `(kLaneWidth - 16) * s`，高度 = `kNoteHeight * s`，左右各内缩 `8 * s`。
- 音符在第 i 条轨道的中心 x = `vanishing_x() + (near_lane_center(i) - vanishing_x()) * s`，其中 `near_lane_center(i) = field_x() + (i + 0.5) * kLaneWidth`。**注意不是** `field_x() + i * kLaneWidth` 直接乘 s——那样会整体偏向左半边。
- 顶/底宽差只有 5~10%，**用矩形就够**，省掉一次几何调用（性能原因见第八节）。
- 颜色按**轨号**取四色（不再是奇偶两色）：`Theme::lane::colors[i]`——lane 0 青 `#00FFFF`、lane 1 洋红 `#FF00FF`、lane 2 黄 `#FFFF00`、lane 3 绿 `#00FF00`；漏击 `#800000`。
- 音符要有**立体感**：顶面亮、底缘 3~4px 压暗、左右各 1px 一亮一暗。

### 3. 长按条 = 梯形

- 尾端深度 `d_tail = (note.end_time - song_now) * pixels_per_second`（**可能是负的**，因为尾端已经在过去）。
- `s_tail = scale_at_depth(d_tail)` 会被钳到上限 1.30 → 尾端不会撑爆屏幕。
- 长按条是**一个梯形**（下端更宽），用 `Paint::geometry` 画。
- 头端与音符头对齐。

### 4. 判定线不变

满宽、在 `kJudgmentY`（610）。**它是玩家和音符的接触面，宽度不能变**——变窄了就和手指对不上了。

### 5. CRT 外壳（overlay）

游戏内容不铺满整块画布，而是**陷在一个显示器屏幕里**：

- **外壳边框**：四周各 24px 宽的塑料框。银灰 `#c0c0c0`，带 2px 斜角（左上 `#ffffff`、右下 `#808080`），和 `Theme::surface` 那套一致。内沿再加 2px 内阴影。
- **扫描线**：屏幕区内每 3 个逻辑像素一条 `Theme::terminal::scanline`（`#06090a`）。
- **玻璃反光**：左上到右下，一道很淡的斜向白（alpha ~16~24）。
- **四角暗角**：径向渐变的黑色 alpha（边缘 ~100~130）。

**实现方式（性能硬要求，必须照做）**：上面这些东西**绝对不能每帧画**（扫描线 alone 就是 240 次 fill）。

→ **一次性生成一张贴图**：
1. 新增 `tools/make_crt_overlay.py`（Python + Pillow，**产物提交进仓库**，干净检出不需要 Python）。
2. 产物：`assets/y2k/game/crt-overlay.png`，**1280×720 RGBA、背景全透明**，只含边框、扫描线、反光、暗角。
3. 运行时：`Resources::texture("assets/y2k/game/crt-overlay.png", false)` 拿一次（**缓存，程序结束才释放**），每帧一次 `Paint::texture`，叠在所有游戏内容之上。

**这张图是自己生成的、不是下载素材**，许可归本项目。在 `assets/y2k/README.md` 里补一条说明（那张表列的是上游来源，别让自产的混进去说不清）。

**边框宽度（24px）、扫描线间距（3px）、反光角度要和 3D 视图（`retro3d_view.cpp`）里的 CRT 内框用同一套数字**，否则菜单 / 游戏 / 3D 三个场景还是拼不起来。

### 6. HUD = 终端状态行

- **字体换成烘焙位图**：HUD 用 `atlas-mono-11.png` + `kAtlasMono`（等宽，advance 7），判定弹字和标题用 `atlas-regular-11.png` / `atlas-bold-11.png`。
- **别再用 `Paint::debug_text`**（它内部是 `SDL_RenderDebugText`）。改成 `frame.resources.mono()->draw(frame.paint, x, y, text, color, scale)`。
- 配色：正文 `Theme::terminal::text`、数值 `Theme::terminal::accent`、次要信息 `Theme::terminal::dim`、警告 `Theme::terminal::warn`。
- 排成终端状态行：左上谱面标题 + 分数，中上连击数（亮绿），右上音频后端 + 采样率（暗绿）。
- 轨道下方的键名标签也换同一套字体（现在也是 debug 字体）。
- **中文支持**：`Font::load` 的 CJK 参数现成可用（`kAtlasCjk` + `atlas-cjk-14.png`），接上就能显示中文谱面标题。

### 7. 判定弹字

- 字体：`atlas-bold-11.png`（Bold）。
- 配色：PERFECT → `Theme::grade::perfect`、GREAT → `Theme::grade::great`、GOOD → `Theme::grade::good`、MISS → `Theme::grade::miss`。
- **淡出改成量化 alpha**：现在是连续线性 alpha（`view.cpp:195` 之后那段），改成 4~5 档（255 / 192 / 128 / 64 / 0）逐级跳变，像老式 CD 的逐级变暗。
- 位置：判定线正上方，居中于该音符所在轨道。

### 8. 进度条

现在是轨道上方 4px 的判定线色（`view.cpp:148` 附近）。改成终端风格：**凹陷的槽 + 填充部分用 `Theme::terminal::accent`**，放在 HUD 区域（顶部），不要横在路面中间挡视线。

### 9. 配色总表

**这些颜色已经在 `Theme` 里了**（`src/app/theme.hpp`），不要另立一套：

```
屏幕/路面底   #0a0e10    Theme::terminal::background
路面深处      #05070a    新增到 Theme::game
轨道按下      #0d2a16    新增到 Theme::game（暗绿光）
扫描线        #06090a    Theme::terminal::scanline
主文字        #2bd866    Theme::terminal::text
亮文字/判定线 #8affb4    Theme::terminal::bright
数值/强调     #5ce1e6    Theme::terminal::accent
警告/GOOD     #ffb000    Theme::terminal::warn
漏击(音符)    #800000    新增到 Theme::game（漏击）/ Theme::grade::miss（弹字）
lane 0..3     #00ffff #ff00ff #ffff00 #00ff00    Theme::lane::colors
```

**`view.cpp` 现在用的那组 `Theme::game` 里的旧颜色要被换掉**，不要留着两套。

---

## 六、文件落点

| 文件 | 动作 | 职责 |
| --- | --- | --- |
| `src/platform/playfield.hpp` | 改 | 加 `kJudgmentY` / `kHorizonY` / `kCameraDistance` / 缩放上下限；加 `scale_at_depth()`、`y_at_depth()`、`depth_at_y()`、`vanishing_x()`；加 `lane_at_point(x, y)`；**`lane_at` 语义不动** |
| `src/app/theme.hpp` / `theme.cpp` | 改 | 加 `Theme::game` 里的路面/深处/漏击/轨道按下四种颜色；已有五组颜色就是这套风格的落点 |
| `src/app/paint.hpp` / `paint.cpp` | 改 | 若 `geometry` 的用法不够（要逐顶点色、要纹理坐标），在这里加；**不要在 `view.cpp` 里直接调 `SDL_RenderGeometry`** |
| `src/app/resources.hpp` / `resources.cpp` | 改 | 让它能加载 `assets/y2k/game/` 下的贴图（现在只找 `fonts/` 和 `wallpapers/`；加一个 `game/` 子目录的查找，或者给 `Resources` 一个按相对路径取贴图的方法） |
| `src/app/view.hpp` / `.cpp` | 改 | 改用烘焙字体（`frame.resources`）；按第五节重画路面/音符/判定线/HUD/弹字/进度条；`kLineY` 改用 `Playfield::kJudgmentY`；颜色全部改成 `Frame::theme` 里的 |
| `src/app/font.hpp` / `font.cpp` | 一般不用改 | 已经能画汉字；如果需要按需加载新图集，加在 `Resources` 里 |
| `src/platform/desktop/sdl_host.hpp` / `.cpp` | 改 | `lane_at` 支持 y；lane 计算与坐标换算同源（见第四节） |
| `tools/make_crt_overlay.py` | 新增 | 生成 `assets/y2k/game/crt-overlay.png`（Pillow，产物提交） |
| `assets/y2k/game/crt-overlay.png` | 新增（生成物） | CRT 外壳叠加图 |
| `assets/y2k/README.md` | 改 | 补一条：这张是自己生成的，许可归本项目 |
| `tests/core_tests.cpp` | 改 | 加射线法用例；**现有 `test_playfield_lane_geometry`（`:225` 起）不改** |
| `docs/presentation-api.md` | 改 | 第五节「个性化配方」要改（颜色不再是编译期常量那一套，现在在 `Theme` 里）；补「透视」和「游戏画面已拟物化」的说明 |
| `README.md` | 改 | 更新画面描述 |

**`src/core/**` 一行不改。**

---

## 七、实施顺序

**Phase 1 —— View 用上烘焙字体**
1. `View` 从 `frame.resources` 拿 mono / bold / regular 三张脸（不用自己 load）。
2. `View` 里的 HUD、键名标签、判定弹字从 `Paint::debug_text` 换成 `Font::draw`。**先只换字体，不换配色**，跑起来看看。

**Phase 2 —— 透视几何（先做这个，因为它影响输入）**
3. `Playfield` 加常量与 `scale_at_depth()` / `y_at_depth()` / `depth_at_y()` / `vanishing_x()`。
4. `Playfield::lane_at_point(x, y)`（射线法 + 系数钳制）。
5. `sdl_host` 让 lane 计算拿到逻辑 y，并改用 `lane_at_point`。
6. `view.cpp` 的音符 y 和尺寸改成乘 s；长按条改梯形。**先只改音符，不改路面**，确认判定线附近的手感没变。

**Phase 3 —— 路面**
7. 路面改梯形（`Paint::geometry`），分隔线改 5 条收敛射线。
8. 判定线以下的部分同样处理（向下变宽）。

**Phase 4 —— 配色与拟物**
9. `Theme::game` 里换掉旧的轨道/音符色，加路面深处、漏击、轨道按下三种。
10. 音符改成立体块（四色按轨号）；漏击色改暗红。

**Phase 5 —— CRT 外壳**
11. 写 `tools/make_crt_overlay.py`，生成 overlay PNG；`Resources` 加载一次，每帧一次 `Paint::texture`。
12. 核对边框宽度 / 扫描线间距 / 反光角度与 3D 视图里的 CRT 内框一致。

**Phase 6 —— HUD 与弹字**
13. HUD 全部改用位图字体 + 磷光配色，排成终端状态行；中文标题支持。
14. 判定弹字换 Bold 位图字体 + 量化 alpha 淡出。
15. 进度条改成凹陷槽 + 青色填充。

**Phase 7 —— 收尾**
16. `docs/presentation-api.md` 和 `README.md` 更新；`assets/y2k/README.md` 补自产文件说明；测试补齐。

---

## 八、性能（老硬件是硬要求）

1. **CRT overlay 必须是 1 张贴图、每帧 1 次 draw call。** 绝不能每帧画 240 条扫描线。
2. **音符必须是矩形、1 次 fill 或 1 次贴图。** 一屏可能有几百个音符；**绝对不要给每个音符调 `Paint::geometry`**——几百次几何调用在老机器上会掉帧。顶/底宽差只有 5~10%，看不出差别。
   - 只有**路面**（2~3 块）、**分隔线**（5 条）、**长按条**（数量少）用几何。
3. **音符贴图**：初始化时把 5 种音符（4 个 lane 颜色 + 漏击）各画成一张小贴图（`SDL_Surface` → `SDL_CreateTextureFromSurface`，`SDL_SCALEMODE_NEAREST`），每帧每个音符 1 次 `Paint::texture`。透视下音符尺寸随 s 变化，用目标矩形缩放即可。
4. **轨道是静态的**：路面和分隔线每帧画一次即可（十几次几何调用，可忽略）。**注意路面有透视后不是静态的**（音符按下态的暗绿光要跟着变），所以暗绿光那一层可以每帧重画，但只有 4 块。
5. **贴图全部缓存**：`Resources` 就是干这个的，不要每帧 `SDL_LoadPNG` / `SDL_CreateTextureFromSurface`。
6. **字体 atlas 贴图也缓存**：`Font` 和 `Resources` 已经这么做了，沿用。
7. **不要引入浮点密集的模糊/渐变**：玻璃反光和暗角都在预生成的 PNG 里，运行时不做。
8. **目标**：整个游戏画面在中端机器上单帧 < 4ms，老机器 < 12ms，保持 60fps。写完在注释里记一下实测数据。
9. `Paint::debug_text` 和 `Font::draw` 都会改渲染器的 scale，用完必须复位（`Paint::debug_text` 已经复位了，保持这个习惯）。
10. **`Paint::geometry` 的顶点数组要预分配**，不要每帧 `push_back` 到会扩容的容器。

---

## 九、验收标准

**构建与回归**
- [ ] `cmake --build build -j` 通过，无新增 warning（仓库开 `-Wall -Wextra -Wpedantic`）；`ldd build/harker` 里没有 freetype / SDL3_ttf / SDL3_image / SDL3_gpu。
- [ ] `ctest --test-dir build` 和 `ctest --test-dir build-core` 全绿。
- [ ] `tests/core_tests.cpp:225` 起的 `test_playfield_lane_geometry` **未改动且通过**。
- [ ] 新增的射线法测试通过：判定线处与线性映射等价、灭点附近被钳制、越界钳到最外轨。
- [ ] `./build/harker --headless --autoplay --backend null` 仍能跑完，输出与改动前一致。
- [ ] `--record` 录一段再 `--replay` 回放，判定结果与实时一致。
- [ ] **屏幕里没有新增的 `SDL_Render*` 调用、没有字面量颜色、没有 `SDL_RenderPresent`**（`grep` 一遍 `src/app/view.cpp` 就知道）。

**透视**
- [ ] 路面从判定线的 440px 向上收窄到灭点，判定线以下向下变宽。
- [ ] 远处的音符明显更小（1.2 秒后的约为 47%），位置随透视压缩。
- [ ] 分隔线是收敛的射线，不是竖直线。
- [ ] 长按条是梯形，且尾端不会撑爆屏幕。
- [ ] **在判定线附近按，落到哪条轨道与改动前完全一致**（手感没变）。
- [ ] 往画面高处按，落到的轨道与「按到你看到的那个音符」一致。
- [ ] 灭点附近狂点不会跳轨道（系数钳制生效）。

**视觉**
- [ ] 游戏画面四周能看到 CRT 塑料边框 + 内阴影，屏幕区有扫描线、玻璃反光、四角暗角。
- [ ] 轨道是**下凹的槽**（不是纯色块），按下时有暗绿光。
- [ ] 音符是**有厚度的凸块**，四种轨道四种颜色（青/洋红/黄/绿），和 3D 绑键视图的画笔颜色一致。
- [ ] 判定线是磷光绿亮线（不是近白），满宽不变窄。
- [ ] HUD 是终端状态行，字体是烘焙位图（不是 SDL debug 字体），中文谱面标题能显示。
- [ ] 判定弹字是 Bold 位图字体，淡出是**跳变**的（4~5 档 alpha）。
- [ ] **并排看启动页和游戏画面，配色、字体、拟物程度应该像同一个产品。**

**性能**
- [ ] 3D 和游戏都稳定 60fps；老机器上不掉帧。
- [ ] CRT overlay 是 1 次 draw call；音符是矩形/贴图，不是每音符一次几何调用。

---

## 十、容易做砸的地方

1. **画面和输入用两套几何** → 手指落在别的轨道上。透视参数必须放 `Playfield`，两边都用它（`view.cpp:85` 已经是这个模式）。
2. **改了 `Playfield::lane_at` 的语义** → 现有测试 `test_playfield_lane_geometry` 挂掉。射线法另起 `lane_at_point`。
3. **x 和 y 来自不同的换算** → 射线角度错位。lane 计算和坐标转换必须同源。
4. **音符 x 直接乘 s** → 整体偏向左半边。要用「灭点到近端轨道中心的连线」来算。
5. **每个音符调 `Paint::geometry`** → 几百次几何调用，老机器掉帧。音符保持矩形。
6. **长按条尾端不钳制** → `end_time` 已过去 → depth 为负 → s 超过 1.30 → 撑爆屏幕。
7. **`kDrawBehind = 3 s` 的过去音符** → depth 2160 之外 → s 触底 → 一堆音符叠在灭点糊成一条线。要么按 s 下限剔除，要么明确接受那是一条「远处的密集带」。
8. **`scroll_speed` 放大 depth** → 高速档下远处音符极小。要么钳制，要么高速档用更大的 `cam`。
9. **每帧画扫描线** → 240 次 draw call。必须预生成贴图。
10. **每帧多次 fill 画音符** → 一屏几百个音符 = 上千次 draw call。必须预生成贴图。
11. **只换配色不换字体** → 还是两套产品的割裂感（debug 字体和烘焙 atlas 差得很远）。
12. **改了 `kJudgmentY` / `kLaneWidth` / `kPixelsPerSecond`「顺便优化」** → 输入几何和判定对不齐。**这些数一个都不许动**（`kJudgmentY` 只是从 `view.cpp` 搬到 `playfield.hpp`，值不变）。
13. **新旧两套配色常量都留着** → 以后改颜色不知道改哪套。全删掉旧的。
14. **overlay PNG 当成下载素材** → 许可说不清。在 `assets/y2k/README.md` 里标清楚是自产的。
15. **自造的 overlay 和 3D 视图里的 CRT 内框规格不一致** → 三个场景还是拼不起来。边框宽度、扫描线间距、反光角度要用同一组数字。
16. **判定弹字继续用连续 alpha** → 和硬边的像素风不搭。
17. **在 `view.cpp` 里定义颜色常量** → 又多了一套配色真源。颜色加到 `Theme` 里。
18. **改动 `src/core/` 或判定窗口常量** → 本项目最重要的一致性约束，不要碰。

---

## 十一、产出要求

- 改动集中在第六节的表格里，**`src/core/**` 一行都不要改**。
- 提交前自检：`git diff --stat` 里不应该出现 `src/core/`；`ctest` 全绿。
- 在回复里说明：新加了哪些文件、透视参数取了多少（以及为什么）、射线法怎么接的、性能实测数据、哪些地方做了降级（比如 atlas 缺失时怎么退回）、以及 `assets/y2k/README.md` 里自产文件是怎么标注的。
