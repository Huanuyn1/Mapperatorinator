# 提示词：给 MiniMax 编码代理 —— CRT 3D 视角 + 机械键盘涂色绑键

> 本文件整段复制给 MiniMax 即可。里面每条「项目现状」都标注了文件路径和行号，可直接核对。
>
> **注意**：本提示词基于**当前代码**写。仓库里上一版提示词 `docs/prompts/win98-menu-prompt.md` 描述的方案（独立 `UiEvent`、Win98 实体控件、2×2 图标网格）与实际实现已经不同——实际实现复用了 `InputEvent`、控件是字符画的、菜单是终端风格。**请以本文件的事实为准，不要回头照抄旧提示词。**

---

## 任务

在 `harker` 的启动菜单里加一个入口，点进去进入一个**全屏的 3D 复古场景**，用来**可视化地重新绑定 4 条轨道的按键**。

场景分两个：

1. **一台复古大屁股 CRT 显示器**（3D 建模）。点入口后它**从屏幕深处向观众推进出来**并放大；同时画面四周浮出 CRT 的塑料内框和玻璃（扫描线、反光、圆角），让玩家感觉**「我现在这块屏幕就是这台显示器的屏幕」**。鼠标移动可以转动它，能看到厚机身、底座和背面。
2. **一把古早机械键盘**（3D 建模）。向下滚动（或向下拖）从 CRT 场景过渡到键盘场景。

在键盘场景里，玩家用**四支画笔**（四种颜色，各对应一条虚拟轨道）**给键帽涂色**，从而把某个物理键**绑定**到某条轨道。涂完**立即生效**（不用重启，进游戏就能用新键）**并写入配置文件**（下次启动还在）。

在 CRT 场景里，CRT 前面板上有**一个显眼的大按钮**，点它 → 模型**慢慢退回**，退出 3D 视图回到选项页。

---

## 一、硬约束

1. **不新增任何构建依赖。** 只用已经链接的 SDL3 核心 + 现有依赖。**禁止**引入 SDL3_ttf / SDL3_image / SDL3_gpu / 任何第三方库；禁止改 `cmake/Dependencies.cmake` 里 SDL3 的 FetchContent 段。
   → 这意味着 **3D 必须自己软件光栅化**（详见第四节），字体只能用现有的位图 atlas，图标只能用 `SDL_LoadPNG`。
2. **不修改 `src/core/**` 任何文件。** 判定一致性是本项目最核心的约束。
3. **不改变判定语义。** 「同一份输入在任何机器上逐音符一致」是硬指标。
4. **现有测试必须仍然通过**：`ctest --test-dir build` 和 `ctest --test-dir build-core` 全绿。
5. **`./build/harker --headless --autoplay --backend null` 必须仍能跑完**（3D 视图是菜单的一部分，headless 下不弹菜单）。
6. **必须能在老硬件上跑。** 本项目的适配范围包含老机器和手机（见 `model-clever-nebula.md`）。3D 部分必须按「低内部分辨率 + 少三角形 + 每帧零堆分配」来做，并给出画质档位。**详细预算见第七节。**
7. **3D 视图只属于菜单阶段。** 菜单阶段本来就没有音频输出（`src/app/main.cpp:345` 才创建 `AudioOutput`），3D 里不要放声音。
8. 菜单文案要走现有的中英双语表（见第二节第 6 条），不要在代码里写字面量。

---

## 二、项目现状（已核实，可直接采信）

### 1. 菜单状态机与控件体系

`src/app/menu.hpp:16`：
```cpp
enum class MenuScreen { Startup, Options, Background, Playing };
```
**没有页面栈**，页面之间靠 `screen_` 直接赋值切换。

`src/app/menu.cpp:20-45` 的匿名命名空间里是**控件 ID 枚举**（整个菜单的「动作表」）：
```cpp
enum Control {
  kNone = -1,
  kPlay = 0,
  kOptions,
  kQuit,
  kMainMinimize, kMainMaximize, kMainClose,
  kOptionsMinimize, kOptionsMaximize, kOptionsClose,
  kSlider0,
  kFullscreen = kSlider0 + 5,
  kShowFps, kRadioNormal, kRadioHidden,
  kLanguageEnglish, kLanguageChinese,
  kBackgroundButton, kRestoreDefaults, kCalibrateOffset,
  kMessageOk, kMessageClose, kBackgroundClose,
  kWallpaper0,  // 区间基址
};
```

**没有统一的 Widget 基类**，控件是「一个 int ID + 平行数组/裸成员 + 一个 switch」的形状。加一个新控件要改 5 处：`enum Control`、`layout()`、`control_at()`、`activate()`、绘制处。

关键函数（`src/app/menu.cpp`）：

| 函数 | 行号 | 作用 |
| --- | --- | --- |
| `void Menu::layout()` | 297-357 | **所有控件矩形只在这里算一次**，绘制和命中测试读同一份数据 |
| `int Menu::control_at(float x, float y) const` | 389-432 | 命中测试，返回 `Control` ID |
| `void Menu::handle_event(const InputEvent&)` | 498-512 | 事件入口：键盘走 `key_down`，指针走 motion/down/up |
| `void Menu::key_down(SDL_Keycode)` | 514-590 | 键盘导航，每页一段 switch |
| `void Menu::activate(int control)` | 592-649 | 鼠标/回车激活，`screen_` 切换都写在这里 |
| `void Menu::adjust(int control, int direction)` | 651-664 | ←/→ 的效果 |
| `void Menu::draw()` | 928-939 | 自己调 `SDL_RenderPresent`；绘制顺序：背景 → 主窗口 → 选项窗 → 壁纸窗 → 提示框 |

**键盘焦点是整数递增循环**（`menu.cpp:544-550`），依赖 ID 连续：
```cpp
focus_ = focus_ > kFirstOptionsControl ? focus_ - 1 : kLastOptionsControl;
focus_ = focus_ < kLastOptionsControl ? focus_ + 1 : kFirstOptionsControl;
```
所以**新增的控件 ID 必须排在 `kFirstOptionsControl = kSlider0`（`menu.cpp:48`）和 `kLastOptionsControl = kCalibrateOffset`（`menu.cpp:49`）之间**，否则键盘走不到它。也**不能排在 `kWallpaper0` 之后**（`activate()` 的 `default:` 分支用 `control >= kWallpaper0` 判断，`menu.cpp:646`）。

窗口尺寸（`menu.cpp:51-58`）：主窗口 480×310、选项窗口 600×430、壁纸窗口 700×450、消息框 360×150。子窗口相对父窗口偏移 `kWindowOffset = 40.0f`（`menu.cpp:61`）。

**菜单当前是纯演示**，`src/app/menu.hpp:23-25` 的注释写得很清楚：
> The options are a demonstration. The controls move, the numbers change and the language and the wallpaper switch, but nothing is saved and nothing reaches the game.

主窗口里那行键名是**硬编码**的（`menu.cpp:748`：`term_text(x0, keys_y, "D F J K", term::kAccent);`），不跟随配置。**本次要做的事情会打破「不落盘」这条限制，这是有意的**——键位绑定必须真的生效并保存。README 和 `docs/presentation-api.md` 第 10 节里「启动菜单的选项不落盘」的描述要一并更新。

### 2. 输入事件（注意：没有 UiEvent，也没有滚轮）

`src/platform/input.hpp:10-27`：
```cpp
struct InputEvent {
  enum class Source : std::uint8_t { Keyboard, Touch, Mouse };
  int lane = -1;              // 非轨道事件为 -1
  bool down = false;
  Source source = Source::Keyboard;
  std::int64_t event_ns = 0;
  std::int64_t recv_ns = 0;
  // For the user interface. The game does not read these.
  bool motion = false;            // 指针移动
  float x = 0.0f;                 // 指针位置（逻辑像素）
  float y = 0.0f;
  SDL_Keycode key = SDLK_UNKNOWN; // 键盘事件的键
};
```

**两个必须补的缺口**：
- **没有滚轮字段**。`SDL_EVENT_MOUSE_WHEEL` 在 `sdl_host.cpp` 里完全没处理。3D 视图要用滚轮切换场景，所以要给它加一个字段（例如 `int wheel = 0;`），并在 `sdl_host.cpp` 里处理 `SDL_EVENT_MOUSE_WHEEL` 上报。
- **没有相对位移**。`x`/`y` 是绝对逻辑像素。3D 视图要用鼠标「转动」模型，需要自己在 `Menu` 里记住上一帧指针位置、算 delta。

键盘事件**全部上报**（`sdl_host.cpp:135-150`）：绑定了的键带 `lane`，没绑定的 `lane = -1`，`event.key` 是 `SDL_Keycode`。

### 3. 拟物绘制层（可以复用，但 3D 要另起炉灶）

`src/app/skeuo.hpp`：
- 配色常量：`namespace skeuo::color`（`:19-32`）：`kSurface #c0c0c0`、`kButtonHighlight #ffffff`、`kButtonFace #dfdfdf`、`kButtonShadow #808080`、`kWindowFrame #0a0a0a`、`kDialogBlue #000080`、`kDialogBlueLight #1084d0`、`kDialogGray #808080`、`kDialogGrayLight #b5b5b5`、`kText #222222`、`kTitleText #ffffff`、`kBlack #000000`。
- 终端配色：`namespace skeuo::term`（`:36-44`）：`kBackground #0a0e10`、`kScanline #06090a`、`kText #2bd866`（磷光绿）、`kBright #8affb4`、`kDim #1b743f`、`kAccent #5ce1e6`（青）、`kWarn #ffb000`（琥珀）。
- 尺寸常量（`:47-56`）：`kWindowPadding=3`、`kTitleBarHeight=20`、`kTitleButtonWidth=16`、`kTitleButtonHeight=14`、`kCheckboxSize=13`、`kRadioSize=12`、`kSliderTrackHeight=4`、`kSliderThumbWidth=11`、`kSliderThumbHeight=21`、`kLabelSpacing=6`。
- 基础原语（`:94-105`）：`contains`、`inset`、`fill`、`ring`、`frame`、`draw_pixels`、`draw_gradient`。
- 拟物原语（`:112-122`）：`draw_window`、`draw_button`、`draw_field`、`draw_terminal_screen`、`draw_floating_shadow`。
- 标题栏（`:126-138`）：`struct TitleBar { bar; minimize; maximize; close; }`、`title_bar(window)`、`draw_title_bar(...)`、`draw_title_button(..., char which, bool pressed)`。
- **控件原语（`:142-149`）已经实现但全仓库无人调用**：`draw_checkbox`、`draw_radio`、`draw_slider`、`slider_track`、`slider_thumb`。
- 硬阴影 `draw_floating_shadow`（`skeuo.cpp:257-279`）：2px 实心黑边 + 棋盘格抖动渐隐 6px，无模糊无圆角。

字体（`src/app/skeuo.hpp:61-90`）：
```cpp
class Font {
  bool load(SDL_Renderer*, const std::string& ascii_png, const AtlasMetrics& metrics,
            const std::string& cjk_png = {}, const CjkAtlas* cjk = nullptr);
  float height() const;
  float advance() const;
  float measure(std::string_view text, float scale = 1.0f) const;
  void draw(SDL_Renderer*, float x, float y, std::string_view text, SDL_Color color,
            float scale = 1.0f) const;
};
```
`Menu` 里有 `bold_`（标题栏）和 `mono_`（终端）两个实例，`Menu::init` 里加载（`menu.cpp:248-261`）。**没有 atlas 时自动退回 SDL 内置 8×8 点阵**（`skeuo.cpp:125-133`）。

位图 atlas（`src/app/font_atlas_data.hpp`，由 `tools/bake_font_atlas.py` 生成，文件头写明不要手改）：

```cpp
struct AtlasMetrics { int cell_w, cell_h, ascent, descent; unsigned char advance[95]; };
inline constexpr int kAtlasFirst = 0x20;   // 22
inline constexpr int kAtlasCount = 95;     // 23
inline constexpr int kAtlasColumns = 16;   // 24
inline constexpr AtlasMetrics kAtlasRegular = {...};  // 27
inline constexpr AtlasMetrics kAtlasBold    = {...};  // 39
inline constexpr AtlasMetrics kAtlasMono    = {...};  // 51（advance 全为 7，等宽）
struct CjkAtlas { int cell_w, cell_h, advance, columns; const char* chars; };  // 63-69
inline constexpr CjkAtlas kAtlasCjk = {14,14,14,16, "一上下不个中主乐会保偏…"};  // 71-72
```
atlas 是 16 列网格的 PNG，白色字形 + 透明底，运行时用 `SDL_SetTextureColorMod` 染色：
`assets/y2k/fonts/ms-sans-serif/atlas-regular-11.png`、`atlas-bold-11.png`、`assets/y2k/fonts/departure-mono/atlas-mono-11.png`、`assets/y2k/fonts/cjk/atlas-cjk-14.png`。

**重要**：atlas 的**位图数据在 PNG 里**，`font_atlas_data.hpp` 只有度量。3D 视图里要在键帽顶面印字，需要用 `SDL_LoadPNG` 把 atlas PNG 读成 surface 拿像素——`SDL_LoadPNG` 在 SDL 3.4.22 **核心里**（`include/SDL3/SDL_surface.h:714`，实现 `src/video/SDL_stb.c:416`），**不需要 SDL3_image**。

终端小图形（勾、标题栏三键、单选钮）在 `src/app/skeuo_glyphs.hpp`：`struct PixelRun { unsigned char y, x0, x1; }` 数组，由 `tools/svg_pixel_runs.py` 从 98.css 的 SVG 生成，配合 `skeuo::draw_pixels` 画。

### 4. 按键绑定体系（要接进去的部分）

`src/platform/keymap.hpp:18-28`：
```cpp
struct Keymap {
  struct Binding {
    std::string key;  // the platform's name for the key
    int lane = 0;     // the virtual lane it presses
  };
  std::vector<Binding> bindings;
  std::vector<std::string> keys_for(int lane) const;
};
```
- `bindings` 是 **vector**（保留插入顺序），**支持多个物理键绑同一条轨**（`keymap.hpp:8-13` 的注释明说）。
- `keymap_label(keymap, lane)`（`keymap.cpp:13-18`）：lane 无键→空串；1 个键→该键名；多个→`第一个键名 + "+" + 其余个数`（例如 `D+1`）。
- `validate_keymap(keymap, error)`（声明 `keymap.hpp:38`，SDL 实现在 `src/platform/desktop/keymap_sdl.cpp:108-120`）：键名认不出就返回 false 并写 error（含 `key_name_suggestions` 给的候选）。
- 键名是 **SDL 的 scancode 名字符串**：`"D"`、`"Space"`、`"Left Shift"`、`"Up"`、`"1"`、`"Keypad 1"`，大小写不敏感。
- 名字→scancode：`scancode_for_key_name(name)`（`keymap_sdl.cpp:59-70`），先试 `SDL_GetScancodeFromName`，再查 25 条别名表（`keymap_sdl.cpp:23-32`，如 `semicolon`→`;`、`esc`→`Escape`、`shift`→`Left Shift`）。
- **scancode→名字**：`SDL_GetScancodeName`。
- **反向（keycode→键名）没有现成函数**。注意 `InputEvent::key` 是 **`SDL_Keycode`**，不是 scancode；要拿到键名得先 `SDL_GetScancodeFromKey(event.key)` 再 `SDL_GetScancodeName`。**这个换算函数要新写**（放 `src/platform/desktop/keymap_sdl.cpp` 里最合适）。

绑定如何进入运行时：
- `SdlHost::Options::keymap`（`sdl_host.hpp:19-28`）在 `SdlHost::init` 里解析成 `std::vector<std::pair<SDL_Scancode,int>> bindings_`（`sdl_host.hpp:69`），解析代码在 `sdl_host.cpp:67-89`，**解析失败会提前返回 false**。
- `bound_lane(bindings, scancode)`（`sdl_host.cpp:11-17`）把 scancode 映射成 lane。
- **`bindings_` 只在 `init()` 填一次，没有 setter。**「立即生效」需要新增 `SdlHost::set_keymap(const Keymap&)`（把 `init` 里那段解析+校验抽成一个可复用的函数，失败时保留旧绑定并返回 false + error）。
- 轨道下方的键名标签 `View::lane_labels_` 是**构造期成员**（`src/app/view.hpp:55`），构造时由 `main.cpp:306-312` 用 `keymap_label(config.keymap, lane)` 算出。**立即生效**需要新增 `View::set_lane_labels(std::vector<std::string>)`。

### 5. 配置（要补「保存」）

`src/app/config.hpp:26-38`：
```cpp
struct Config {
  platform::Keymap keymap;
  std::vector<std::pair<int, int>> columns;
  bool has_columns = false;
  static Config defaults();
  static Config load(const std::string& path, std::string* error);
};
inline constexpr const char* kConfigPath = "harker.conf";   // config.hpp:41
```
- `Config::defaults()`（`config.cpp:36-42`）：`bindings = {{"D",0},{"F",1},{"J",2},{"K",3}}`。
- **`Config` 只有读，没有写**（`config.cpp` 里没有任何 `ofstream`）。**本次要新增 `Config::save(const std::string& path, std::string* error)`。**
- 文件格式（`config.cpp:44-146`）：行式 INI，两个节 `[keys]` 和 `[columns]`，`#` 注释，空行忽略。
  - `[keys]` 每行 `<键名> <lane>`：**最后一个词是 lane，前面全部拼起来是键名**（所以键名可以含空格，如 `Left Shift`）。lane 必须在 `0..kGameLanes-1`。
  - `[columns]` 每行 `<谱面列> <虚拟轨>`。
  - **`[keys]` 节整体替换内置绑定**；文件里没有 `[keys]` 节才用默认值。
  - 未知节名 / 值在节外 → 抛 `std::runtime_error`。
- 路径：**当前工作目录下的裸文件名 `harker.conf`**（不是 XDG），可用 `--keymap FILE` 覆盖（`main.cpp:104-105` → `opt.config_path`）。
- `harker.conf.example`（33 行）是格式范例，含中文注释。
- **配置启动时读一次，没有热重载**（`Config::load` 只在 `main.cpp:225` 被调用）。
- **`tests/core_tests.cpp` 只测 core，没有 config/keymap 的测试。** 本次要补一个 save/load 往返测试。

### 6. 菜单文案表

`src/app/menu_text.hpp`：`namespace harker::app::text { struct Strings {...}; inline constexpr Strings kEnglish{...}; inline constexpr Strings kChinese{...}; }`。
`struct Strings`（`:11-53`）按窗口分组列出**所有**文案（标题栏、主窗口、选项窗、提示框、壁纸窗），中英各一份。**菜单里不允许出现任何字面量**，加文案必须改这个表两份。

**加了中文之后必须重跑 `tools/bake_font_atlas.py`**，把新字烘进中文 atlas（`kAtlasCjk` 的 `chars` 字符串），否则中文显示不出来。

### 7. 轨道颜色（要新增一组）

`src/app/view.cpp:21-30` 里的颜色常量**只按奇偶分两套**，**没有按轨号分配的颜色**：
```cpp
constexpr SDL_Color kLaneEven = {26, 26, 38, 255};
constexpr SDL_Color kLaneOdd  = {32, 32, 48, 255};
constexpr SDL_Color kNoteEven = {100, 190, 255, 255};
constexpr SDL_Color kNoteOdd  = {255, 180, 90, 255};
```
轨底色按 `i % 2` 选（`view.cpp:107`），音符色按 `it->lane % 2` 选（`view.cpp:129`）。

**你要新增一组「4 条轨道各自的颜色」**，给 3D 视图的画笔用。**必须从 DOS 16 色调色板里挑**，否则在 16 色抖动量化下会偏色：
- lane 0 = `#00FFFF`（青）
- lane 1 = `#FF00FF`（洋红）
- lane 2 = `#FFFF00`（黄）
- lane 3 = `#00FF00`（绿）

建议把这组常量放在 `src/app/skeuo.hpp` 的 `namespace skeuo::lane` 里（或者新文件），**不要去改 `view.cpp` 现有的奇偶配色**（那是游戏画面，动了会影响观感和现有测试）。

### 8. 流程

`src/app/main.cpp`：
- `run()` 顺序：读配置（:225）→ 校验键名（:232）→ 载谱面（:241）→ 列映射（:244）→ 建 Game（:255）→ 载音频资源（:272）→ **建窗口/渲染器**（:291-313）→ **菜单循环**（:318-330）→ **建 Mixer + AudioOutput**（:332-350）→ 游戏循环（:365-410）。
- 菜单循环：
  ```cpp
  if (host && !opt.skip_menu) {
    app::Menu menu;
    menu.init(host->renderer(), host->width(), host->height());
    for (;;) {
      if (!host->poll(&menu, &on_menu_input, &on_menu_focus_lost, &on_menu_focus_gained) ||
          menu.quit_requested()) { host->shutdown(); return 0; }
      menu.draw();
      if (menu.screen() == app::MenuScreen::Playing) break;
    }
  }
  ```
  `Menu` 是**栈对象**，`Menu::init` 只收 renderer 和尺寸，**拿不到 Keymap/Config**——要改。
- `main.cpp:296-300` 把 `config.keymap` 交给 `host_options.keymap`；`main.cpp:306-312` 用它生成轨道标签。
- 游戏循环每帧：`host->poll(game.get(), &on_input, &on_focus_lost)` → 时钟 → 脚本输入 → `session.advance` → 收集判定 → 填 `ViewState` → `view->draw(state)`。
- **菜单事件和游戏事件是两条独立回调**（`main.cpp:195-205` vs `165-182`），菜单阶段 `Game::press()` 一次都没被调用过。

### 9. 全仓库没有 3D

grep `matrix|perspective|projection|easing|lerp|tween|interpolat|animate|3d|depth|camera` 在 `src/` 里**零命中**（只有 `skeuo.hpp:107-109` 一句注释说「That is the whole of the 3D look」——指的是两层 1px 描边做的凹凸错觉）。`SDL_RenderGeometry` 也没被使用；全部绘制是 `SDL_RenderFillRect` 和 `SDL_RenderTexture`。

**没有矩阵、没有投影、没有相机、没有深度缓冲、没有缓动函数、没有动画状态机。** 这些都要你从零写。

---

## 三、交互流程（分镜，请照此实现）

### 状态

```
Options ──点「Key Bindings」入口──▶ Console3D(CRT) ──滚轮向下──▶ Console3D(Keyboard)
   ▲                                    │                              │
   └────点 CRT 上的大按钮 / 按 Esc──────┴──────────────────────────────┘
```

### 入场动画（900ms）

点入口后：
1. **0ms**：桌面和选项窗口立刻消失（不要做交叉淡出，Win98 风格是瞬时的），3D 视图占满 1280×720。
2. **0→900ms**：CRT 模型从**屏幕深处**向观众推进并放大（缩放 0.02→1.0，深度 z 从远到近），用 **ease-out cubic**（`1-(1-t)^3`）。同时画面四周**浮出 CRT 的塑料内框**（圆角、米黄/灰的塑料）和**玻璃**（极淡的扫描线 + 一道斜向反光 + 四角暗角），从边缘向内收拢。
3. **900ms 起**：模型稳定，可以用鼠标转动。

最终构图要读成「**玩家这块屏幕就是这台大屁股显示器的屏幕**」：CRT 的屏幕玻璃几乎铺满整个视口，机身只在四边露出一圈厚度。

### 鼠标转动

- 鼠标移动 → 相机 yaw/pitch 变化。**pitch 限幅 ±35°**，yaw 无限。
- **带阻尼**：目标角随鼠标增量累积，实际角度用一阶低通追随（`angle += (target - angle) * 0.18`），松手后有惯性余韵（0.92 衰减）。
- 指针位置用绝对逻辑坐标（`InputEvent::x/y`），**delta 自己在 Menu 里算**（记住上一帧指针位置）。

### 向下滚动 → 键盘场景

- **滚轮向下**（或按住拖拽向下划）→ 相机沿 Y 轴下移，CRT 向上淡出，机械键盘从下方升起，**500ms 过渡**。
- 滚轮向上 → 回到 CRT。
- 键盘场景里同样可以鼠标转动。

### 键盘场景：四支画笔 + 涂色绑键

- 键盘模型上有 **12 个键帽**，每个键帽顶面印着一个**物理键名**。建议这 12 个键：`A S D F G H J K L ; ' .`（覆盖默认的 D F J K，也给玩家别的选择）。
- 画面上方（2D 叠加层，用 `skeuo::Font` 画）显示**四支画笔**，每支笔下方标注轨道号和当前绑定的键，例如：
  ```
  [1] lane 0  aqua     -> D
  [2] lane 1  magenta  -> F
  [3] lane 2  yellow   -> J
  [4] lane 3  green    -> K
  ```
- **选画笔**：点画笔，或按数字键 `1`~`4`。当前选中的画笔有明显的边框高亮。
- **涂色**：选好画笔后**点击某个键帽** → 该键帽顶面涂成画笔颜色（= 该键绑定到该 lane），并且**自动从其它 lane 解绑**（一条 lane 最多一个键，一对一）。
- **已绑定的键帽**初始就有颜色（默认 D→lane0、F→lane1、J→lane2、K→lane3）。
- **点已绑定的键帽**用当前画笔颜色覆盖 = 改绑到另一条 lane。
- 每次改动：① 更新 `Keymap`；② **立即写进 `SdlHost`**（`set_keymap`）；③ **立即更新轨道标签**（`View::set_lane_labels`）；④ **立即写文件**（`Config::save`）。写文件失败要在画面上给一个 Win98 风格提示框说明原因，但**绑定本身仍然生效**（不要因为存盘失败丢掉用户的操作）。

### 3D 拾取（射线）

点击键帽/按钮要判断点到了哪个物体。**不要用读回像素的办法**，用射线求交：
- 每个可交互物体（键帽、大按钮）在建模时保存一份**世界坐标 AABB**。
- 把指针的屏幕坐标反投影成一条世界空间的射线，与每个 AABB 求交，取最近的命中。
- 反投影：已知内部分辨率、相机参数，把屏幕点映射回射线方向。

### 大按钮（退出 3D 视图）

CRT 前面板（老式 CRT 下巴那一大块）正中放**一个显眼的大按钮**，Win98 风格：凸起斜角、里面有字 `EXIT`。尺寸约为机身正面宽度的 1/4，明显大于其他元素。

点它 → **退回动画**：模型在 700ms 内**慢慢缩回屏幕深处**（缩放 1.0→0.02，深度往远处推），同时 CRT 的玻璃内框向内收拢消失 → 回到 Options 页。

（如果实现时觉得按钮放在面板上不好点，**允许同时在屏幕画面中央下方也放一个同款大按钮**，指向同一个动作。）

### 键盘也能退出

3D 视图里按 **Esc** → 同样走退回动画回 Options 页。

---

## 四、3D 渲染管线（本任务的技术核心）

**因为不能引入 SDL3_gpu，只能软件光栅化。** 好消息是：模型全部由**长方体**拼成，而长方体是软件光栅化最擅长的形状；再配合低内部分辨率 + 16 色有序抖动，出来的正是 Win95 屏保那个味道，性能也够老机器。

### 4.1 帧流程

```
1. 更新相机（阻尼）、更新动画时间轴
2. 遍历模型：每个 box 生成 6 个面 → 每个面 2 个三角形 → 顶点变换（yaw/pitch → 视图 → 透视投影）
3. 背面剔除（按变换后法线与视线方向）
4. 按三角形平均深度排序（画家算法，近的先画）
5. 扫描线填充每个三角形到软件缓冲
   - 每个三角形算一个亮度（方向光 + 朗伯漫反射 + 环境光）
   - 用 4×4 Bayer 有序抖动把亮度量化到 16 色调色板
6. 把软件缓冲上传成纹理，NEAREST 放大到 1280×720 画出来
7. 在 1280×720 上用 skeuo 原语叠加：CRT 玻璃/内框/扫描线/反光/暗角、画笔条、提示框
```

### 4.2 缓冲与纹理

```cpp
// 初始化时创建一次
SDL_Surface* surface_ = SDL_CreateSurface(kInternalW, kInternalH, SDL_PIXELFORMAT_RGBA8888);
SDL_Texture* texture_ = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888,
                                          SDL_TEXTUREACCESS_STREAMING, kInternalW, kInternalH);
```
每帧：写像素 → `SDL_UpdateTexture(texture_, nullptr, surface_->pixels, surface_->pitch)` → `SDL_SetTextureScaleMode(texture_, SDL_SCALEMODE_NEAREST)` → `SDL_RenderTexture(renderer, texture_, nullptr, &dst)`（dst 铺满 1280×720）。

**注意 `SDL_UpdateTexture` 的 pitch**：surface 的 `pitch` 通常是 `width * 4`，但要用 `surface_->pitch` 实际值，不要写死。

也可以直接自己管像素缓冲（`std::vector<std::uint32_t>`），再用 `SDL_CreateTexture` + `SDL_UpdateTexture` 上传——**这样能自己控制 pitch，也少一次 surface 开销**。两种都行，选一种。

### 4.3 投影

- 透视投影即可，**近平面裁剪必须做**（否则旋转时模型会穿过相机而爆面）。
- 建议相机：视距约 3.2 个单位，FOV 约 45°，模型缩放到合适大小。
- 顶点用 `float` 足够（模型只有几百个顶点，不需要 double）。

### 4.4 16 色调色板与抖动

**DOS 标准 16 色调色板**（就是终端配色那套）：

```
0  #000000  1  #000080  2  #008000  3  #808000
4  #800000  5  #800080  6  #008080  7  #C0C0C0
8  #808080  9  #0000FF 10  #00FF00 11  #FFFF00
12 #FF0000 13  #FF00FF 14  #00FFFF 15  #FFFFFF
```

- 每个三角形算出一个亮度 `shade ∈ [0,1]`，在调色板的**灰阶梯度**（8 灰 + 8 彩）里找基准色，再用 **4×4 Bayer 矩阵**做有序抖动，在相邻两档之间选择，得到经典的斑马纹渐变。
- **Bayer 矩阵每帧的偏移必须固定**（用像素坐标 `% 4` 取值）。如果按帧交替偏移会产生噪点动画，年代感会变成「脏」。
- 材质本身带颜色时（键帽涂色、CRT 机身米黄），先做**亮度缩放**再量化——不要直接量化 RGB。

### 4.5 光照

- 一盏方向光（从左上前方打下来）+ 环境光。Lambert：`shade = ambient + (1-ambient) * max(0, dot(n, l))`。
- `ambient` 取 0.35 左右，保证背光面不会全黑（16 色下全黑很难看）。
- 机身米黄色（`#C0C0C0` 附近的灰或 `#D8C8A8` 这种米色在 16 色下会被量化，所以**直接用 `#C0C0C0` 银灰更稳**，或者选一个能被 16 色表示的米色）。

### 4.6 模型（全部用长方体拼）

**CRT 显示器**（大约 25~30 个 box）：
- 主机身：一个大的长方体，**前浅后深**（老 CRT 的锥形）。用 2~3 个 box 阶梯拼出锥度即可。
- 屏幕：机身正面挖不出洞，所以做法是——机身正面板留一个比屏幕略大的矩形框（4 个 box 围一圈），中间是屏幕面（深色，接近 `#002020` 或纯黑），再在屏幕面上叠一层淡青色玻璃高光。
- 下巴：机身正面下方那一大块（这是「大屁股」的关键视觉），上面放那个大按钮和两个小按钮、一条格栅（几个细长 box）。
- 底座/转盘：一个扁 box + 一个圆柱感（用 8 边棱柱近似，或者直接用扁 box）。
- 散热孔/铭牌：几个深色小 box。
- 背面：散热栅格（几条竖槽）+ 一个圆形接口凸起（用小 box 阵列近似）。

**机械键盘**（大约 60~80 个 box）：
- 底壳：一个略斜的长方体（前面薄后面厚）。
- 键帽阵列：4 排 × 12 列，每键一个略小的 box，**顶面用浅色，侧面用深色**（靠光照自然区分），键帽之间留缝。
- 空格键：横跨 6 个键宽的一个长 box。
- 几个键帽略微倾斜/错位（老机械键盘的键帽有碗形），不必精确，用高度差 1 个单位表示即可。

**注意画家算法的坑**：模型各部分**不能互相穿插**，否则深度排序会出错（穿插处会闪）。设计模型时让相邻 box 刚好相接，不要重叠。

### 4.7 键帽上的字（键名）

键帽顶面要印物理键名。两种做法：

- **方案 A（推荐）**：把 `assets/y2k/fonts/ms-sans-serif/atlas-regular-11.png` 用 `SDL_LoadPNG` 读成 surface（**核心 API，不用 SDL3_image**），取出字符的 1bpp 位图；键帽顶面拆成 2 个三角形，用**重心坐标做仿射纹理映射**贴上去。代码量不大（~80 行），效果最好。
- **方案 B（降级）**：键帽顶面不印字，改为在键盘旁边用 2D 叠加层列一张「键位表」（用 `skeuo::Font` 画）：
  ```
  lane 0 (aqua)    : D
  lane 1 (magenta) : F
  lane 2 (yellow)  : J
  lane 3 (green)   : K
  ```
  颜色对应关系一眼能看出来，复杂度低很多。

**允许先做 B 再补 A**，但最终状态要能让人看出「哪个键帽是哪个键」。

---

## 五、按键绑定的数据流（立即生效 + 落盘）

### 5.1 需要新增/修改的接口

```cpp
// src/platform/desktop/sdl_host.hpp
class SdlHost {
 public:
  // 运行时换绑。失败（键名非法 / lane 越界）时保留旧绑定并返回 false。
  bool set_keymap(const Keymap& keymap, std::string* error);
  // ...
};

// src/app/view.hpp
class View {
 public:
  void set_lane_labels(std::vector<std::string> labels);
  // ...
};

// src/app/config.hpp
struct Config {
  // ...
  static bool save(const std::string& path, std::string* error);
};
```

- `SdlHost::set_keymap` 的实现要把 `sdl_host.cpp:67-89` 那段「解析 bindings + 校验」的逻辑抽成一个私有函数，`init()` 和 `set_keymap()` 共用。**新绑定必须先全部校验通过再替换**，不能改一半。
- `Config::save` 写出的格式必须能被 `Config::load` 读回来（往返一致）：
  - `[keys]` 段，每行 `<键名> <lane>`。**键名含空格没问题**（解析规则是「最后一个词是 lane，前面全是键名」）。
  - 如果 `has_columns` 为真，把 `[columns]` 段也写回去（顺序保持在 `[keys]` 之后）。
  - 写文件用 `std::ofstream`，**先写临时文件再 rename**（避免写一半崩溃损坏配置）。
  - 失败原因（路径不存在、权限不足）写进 `error`。

### 5.2 Menu 怎么拿到 Keymap

现在 `Menu::init(renderer, width, height)` 拿不到配置。改成：
```cpp
void Menu::init(SDL_Renderer* renderer, int width, int height,
                const platform::Keymap& keymap, const std::string& config_path);
```
- `Menu` 持有一份 `Keymap keymap_`（可改）和 `config_path_`。
- 3D 视图改完绑定后，`Menu` 负责写文件（`Config::save`）。
- `main.cpp` 的菜单循环里，每帧检查菜单有没有改绑定：
  ```cpp
  if (menu.keymap_changed()) {
    if (!host->set_keymap(menu.keymap(), &error)) { /* 提示 */ }
    else { view->set_lane_labels(labels_for(menu.keymap())); }
    menu.clear_keymap_changed();
  }
  ```
  （`view` 在菜单阶段已经创建，见 `main.cpp:291-313`；轨道标签的算法照抄 `main.cpp:306-312`。）

### 5.3 一对一绑定

- 涂色模型天然是一对一：**每个物理键最多属于一条 lane，每条 lane 最多一个物理键**。
- 现有 `Keymap` 支持多键共轨，但**这个 3D 界面按一对一来做**（一个键帽一个颜色）。保存时 `[keys]` 段写 4 行。
- 如果玩家把某条 lane 的键「涂掉」了怎么办？**不允许涂成「无键」**——每条 lane 至少留一个键，界面上一条 lane 的最后一个键不能被涂成别的颜色（点击时给个提示）。

### 5.4 现有文案要改

`src/app/menu_text.hpp` 里选项页的提示写着「nothing here is saved」（英文）/「这里的设置不会保存」（中文）。**键位绑定这一项现在真的会保存**，所以要么改成更准确的措辞，要么在 3D 视图里单独说明。README 和 `docs/presentation-api.md` 第 10 节里「启动菜单的选项不落盘」的描述同样要更新。

---

## 六、文件落点

| 文件 | 动作 | 职责 |
| --- | --- | --- |
| `src/app/retro3d.hpp` / `.cpp` | 新增 | 3D 管线：向量/矩阵、透视投影、背面剔除、画家算法、光栅化、Bayer 抖动、16 色调色板 |
| `src/app/retro3d_models.hpp` / `.cpp` | 新增 | CRT 与键盘的 box 模型定义；键帽数据（物理键名、所属 lane、顶面贴图） |
| `src/app/retro3d_view.hpp` / `.cpp` | 新增 | 3D 视图状态机：相机、动画时间轴、射线拾取、画笔选择、涂色、场景切换 |
| `src/app/menu.hpp` / `.cpp` | 改 | 新增 `MenuScreen::Console3D`、新控件 ID、选项页入口、3D 视图绘制分支、keymap 存取 |
| `src/app/menu_text.hpp` | 改 | 新增中英文案（改完**必须重跑 `tools/bake_font_atlas.py`**） |
| `src/app/config.hpp` / `.cpp` | 改 | 新增 `Config::save()` |
| `src/platform/desktop/sdl_host.hpp` / `.cpp` | 改 | 新增 `set_keymap()`；处理 `SDL_EVENT_MOUSE_WHEEL`（`InputEvent` 要加滚轮字段） |
| `src/app/view.hpp` / `.cpp` | 改 | 新增 `set_lane_labels()` |
| `src/app/main.cpp` | 改 | 菜单拿到 keymap；每帧应用菜单改动的绑定；更新轨道标签 |
| `src/app/skeuo.hpp` | 改 | 新增 `namespace skeuo::lane`（4 条轨道颜色） |
| `tests/core_tests.cpp` 或新测试文件 | 改 | `Config::save`/`load` 往返测试；键名解析测试 |
| `docs/presentation-api.md` | 改 | 补「3D 视图与键位绑定」一节；更新第 10 节的限制描述 |
| `README.md` | 改 | 写清楚键位绑定现在会落盘、3D 视图的入口和操作方式 |

**`src/core/**` 一行不改。**

建议的 3D 视图接口（草案，按你的设计调整）：

```cpp
namespace harker::app {

class Retro3DView {
 public:
  void init(SDL_Renderer* renderer, int width, int height);
  void handle_event(const platform::InputEvent& event);
  void draw();
  bool wants_close() const;          // 用户点了大按钮 / 按了 Esc
  const platform::Keymap& keymap() const;
  bool keymap_changed() const;
};

}  // namespace harker::app
```

---

## 七、性能（老硬件是硬要求）

本项目的适配范围包含老机器和手机（`model-clever-nebula.md` 提到 Android / 鸿蒙 / 桌面），所以：

1. **内部渲染分辨率必须远小于 1280×720。** 默认 **320×180**（56,600 像素），高画质 640×360，低画质 160×90。放大用 `SDL_SCALEMODE_NEAREST`——既省又正好是那个年代的块状感。
   - 顺带好处：分辨率低 → 抖动矩阵的颗粒相对更粗 → 16 色斑马纹更明显，年代感更强。
2. **三角形总数上限 3000**（CRT 约 25 个 box、键盘约 80 个 box → 约 1260 个三角形，留足余量）。**不要为了「更精细」加面数。**
3. **每帧零堆分配。** 顶点数组、三角形数组、排序索引数组全部在初始化时分配好，每帧只改内容不重新分配。用 `std::vector` 的 `resize()` 预分配 + `clear()`，**不要在渲染循环里 `push_back` 到会扩容的容器**（或者预留好容量）。
4. **每帧只上传一次纹理**（一次 `SDL_UpdateTexture`）。
5. **软件光栅化只写内部缓冲**，1280×720 上的叠加层用 `skeuo` 原语画（`fill`/`ring`/`draw_pixels`），这些是 GPU 加速的，几乎不花时间。
6. **不要每帧 `SDL_LockSurface`/`Unlock` 交替**——可以一直持有锁，自己管像素指针，每帧写完直接用；解锁放在 present 之后。
7. **画质档位做成可选项**（放进选项页，复选框或滑块）：Low(160×90) / Medium(320×180，默认) / High(640×360)。老机器上手动调低。
8. **目标**：中画质下整个 3D 视图（光栅化 + 上传 + 叠加）在普通现代机器上单帧 **< 4ms**，在老机器上 **< 12ms**，保证 60fps 不掉帧。写完在注释里记一下实测数据。
9. **别用 `double`**：顶点用 `float`；`sin/cos/atan2` 每帧只算几十次（相机和模型变换），不要在每个顶点上算。
10. 键盘场景比 CRT 场景面数多，进入键盘场景时可以降一档画质。

---

## 八、验收标准

**构建与回归**
- [ ] `cmake --build build -j` 通过，无新增 warning（仓库开 `-Wall -Wextra -Wpedantic`）；`ldd build/harker` 里没有 freetype / SDL3_ttf / SDL3_image / SDL3_gpu。
- [ ] `ctest --test-dir build` 和 `ctest --test-dir build-core` 全绿。
- [ ] `tests/` 里新增的 `Config::save`/`load` 往返测试通过。
- [ ] `./build/harker --headless --autoplay --backend null` 仍能跑完，输出与改动前一致。

**3D 视图**
- [ ] 选项页有一个明显的入口能进 3D 视图，键盘能走到它（注意 `Control` 枚举的 ID 必须落在 `kFirstOptionsControl`..`kLastOptionsControl` 之间）。
- [ ] 入场是「从屏幕深处推进出来」的动画，约 900ms，不是瞬间出现。
- [ ] 画面四周能看到 CRT 的塑料内框和玻璃（扫描线/反光/暗角），读起来像「你在显示器里面看外面」。
- [ ] 鼠标移动能转动模型，能看到厚机身和背面；松手有惯性。
- [ ] 滚轮向下能平滑切到机械键盘，向上切回。
- [ ] CRT 上的大按钮点击后模型慢慢退回（约 700ms），回到选项页；Esc 也能退回。
- [ ] 3D 视图是 16 色抖动的（有可见的斑马纹渐变），不是平滑真彩。

**绑键**
- [ ] 四支画笔颜色分别对应 4 条轨道，键盘上能看出当前绑定（D→lane0、F→lane1、J→lane2、K→lane3）。
- [ ] 选画笔 → 点键帽 → 键帽变色，绑定关系立刻改变。
- [ ] **改完立刻进游戏，按新键能打**（不用重启）。
- [ ] 轨道下方的键名标签同步更新。
- [ ] 退出游戏后配置文件里 `[keys]` 段被更新；**再启动一次，绑定还在**。
- [ ] 配置文件写失败时有明确提示，且绑定本身仍然生效。

**性能**
- [ ] 3D 视图在中画质下稳定 60fps；在低画质档位下老机器也不掉帧。

---

## 九、容易做砸的地方

1. **画家算法 + 互相穿插的模型** → 深度排序错乱、闪烁。设计模型时各部分**刚好相接，不要重叠**。
2. **没有近平面裁剪** → 旋转时模型穿过相机，面会爆开。
3. **抖动矩阵按帧偏移** → 画面出现噪点动画。**用像素坐标 `% 4` 固定取样。**
4. **16 色量化忘了材质色** → 直接量化 RGB 会把米黄机身变成奇怪的绿色。要先做亮度缩放再量化。
5. **每帧堆分配** → 老机器上直接掉帧。顶点/三角形数组预分配。
6. **用 GPU 路径（`SDL_RenderGeometry`）** → 做不了 16 色抖动，年代感就没了。**必须软件光栅化。**
7. **忘了 `InputEvent` 没有滚轮字段** → 场景切换做不了。要补字段并在 `sdl_host.cpp` 里处理 `SDL_EVENT_MOUSE_WHEEL`。
8. **忘了 `InputEvent` 只有绝对坐标** → 鼠标转动会一跳一跳。要自己记上一帧位置算 delta。
9. **改 `Keymap` 但没让 `SdlHost` 和 `View` 同步** → 游戏里还是旧键、旧标签。
10. **`Config::save` 写出自己读不回来的格式** → 加往返测试。
11. **写配置文件时先清空原文件** → 崩溃就丢配置。要先写临时文件再 rename。
12. **改了「选项不落盘」的文案却没改文档** → README 和 `docs/presentation-api.md` 会和实际行为矛盾。
13. **新增中文文案但没重跑 `tools/bake_font_atlas.py`** → 中文显示成空白。
14. **在 3D 视图里放声音** → 菜单阶段根本没有音频输出，会白费功夫。

---

## 十、产出要求

- 改动集中在第六节的表格里，**`src/core/**` 一行都不要改**。
- 提交前自检：`git diff --stat` 里不应该出现 `src/core/`；`ctest` 全绿。
- 在回复里说明：新加了哪些文件、3D 管线怎么实现的、性能实测数据、画质档位怎么切、键位绑定写到哪个文件、以及哪些地方做了降级。
