# 提示词：给 MiniMax 编码代理 —— Win98 拟物启动菜单 + 向外凸出的选项子窗口

> 本文件整段复制给 MiniMax 即可。里面每条「项目现状」都标注了文件路径和行号，可以直接核对。

---

## 任务

在 `harker` 项目里实现一个 **Windows 98 拟物风格的启动菜单**，并配一个 **从主窗口「向外凸出」的完整浮动选项子窗口**。

`harker` 是 C++20 / SDL3 的四键下落式音游，仓库根目录 `/home/yueangy/项目/harker`，Linux x86-64 优先但代码留了跨平台边界。目前它**没有任何菜单**：启动即进游戏，HUD 用 SDL 内置 8×8 点阵字体，绘制原语只有填充矩形和点阵文本。

仓库的 `assets/y2k/` 里已经放好了一套 Win98/千禧年素材（1757 张 Win98 PNG 图标、MS Sans Serif 像素字体、壁纸），但**代码零引用，CMake 也完全没提 `assets/`**。你的任务是把它们用起来，做出最有年代感的那个界面。

---

## 一、硬约束（不可协商，违反即视为没做完）

1. **不新增任何构建依赖。** 只允许使用已经链接的 SDL3 核心 + 现有依赖。**禁止**引入 SDL3_ttf、SDL3_image、SDL3_mixer 或任何第三方库；禁止修改 `cmake/Dependencies.cmake` 里 SDL3 的 FetchContent 段。
2. **不修改 `src/core/**` 任何文件。** 判定逻辑（整数微秒、判定窗口、回放一致性）是本项目最核心的正确性约束，一行都不要碰。
3. **不改变判定语义。** 「同一份输入在任何机器上逐音符一致」是硬指标。菜单引入的新事件**不得**进入 `Session` / `Judge` 路径。
4. **现有测试必须仍然通过**：`ctest --test-dir build` 和 `ctest --test-dir build-core` 全绿。
5. **`./build/harker --headless --autoplay --backend null` 必须仍能跑完**——headless 模式不弹菜单，autoplay 的判定结果不能因为加了菜单而改变。
6. **选项项只做视觉演示**：控件能点、能变色、数值能变，但**不写配置文件、不接真实音频/判定/速度逻辑**。这是纯 UI 演示。
7. **界面文案用英文。** 菜单本来就是英文；项目里也没有中文字体可用。
8. 不要重构与菜单无关的代码。`docs/presentation-api.md` 是本项目的表现层契约，改画面前先读它。
9. **`src/app/view.cpp` 一行都不用改**（除了更新 `view.hpp:33-34` 那句「不加载字体和贴图」的过时注释）。菜单是独立模块。

---

## 二、项目现状（已核实，可直接采信）

### 目录与分层

```
src/core/        谱面、判定、回放、歌曲时钟、混音。不依赖 SDL，也不依赖任何系统头文件
src/platform/    窗口与输入、各平台原生音频
  desktop/       SDL 窗口、SDL_Renderer、输入事件
src/app/         主循环、画面
tests/           core 的单元测试
docs/presentation-api.md   表现层 API 契约，改画面前必读
```

`docs/presentation-api.md` 里写死了几条规则，新代码必须遵守：
- 画面只读主循环填好的 `ViewState`，**不参与判定**；在画面里调用 `Judge` 的任何非 const 方法都会破坏逐音符一致性。
- 不要修改 `ViewState` 指向的对象，它们都是 `const` 指针。
- `lane_down[]` 只用于显示。

### 画面层现状

`src/app/view.hpp` / `view.cpp`：

- `View` 类持有 `SDL_Renderer*`、逻辑宽高，绘制原语只有两个私有成员函数：
  ```cpp
  void fill(float x, float y, float w, float h, SDL_Color color);   // SDL_RenderFillRect
  void text(float x, float y, float scale, SDL_Color color, const char* value); // SDL_RenderDebugText
  ```
- `text()` 的做法是 `SDL_SetRenderScale(renderer, scale, scale)` → `SDL_RenderDebugText(renderer, x/scale, y/scale, value)` → 复位 scale 为 1。
- `view.hpp:33-34` 的注释明说：「No textures or fonts are loaded: the HUD uses SDL's built-in debug font, so the framework has no asset files.」——这句需要更新。
- 逻辑分辨率固定 **1280×720**。letterbox 由 `SdlHost` 负责（`src/platform/desktop/sdl_host.cpp:53-54`）：
  ```cpp
  SDL_SetRenderLogicalPresentation(renderer_, 1280, 720, SDL_LOGICAL_PRESENTATION_LETTERBOX);
  ```
  `View` 内部没有任何缩放/letterbox 逻辑，**你也不需要写**——所有绘制坐标都是 1280×720 逻辑像素。
- 布局常量在 `view.cpp:10-29` 的匿名命名空间里（`kLaneWidth=110`、`kLineY=610`、`kNoteHeight=26`、`kPixelsPerSecond=720` 等），是编译期常量。

### 主循环

`src/app/main.cpp:248-292`，每帧顺序：

1. `host->poll(game.get(), &on_input, &on_focus_lost)` —— 取事件，每个事件带系统给的时间戳
2. `game->clock.update(audio->clock())`，算 `song_now`
3. 脚本输入（`--autoplay` / `--replay`）注入
4. `game->session.advance(song_now)` —— 结算判定
5. 收集新判定，更新 `last_judgement_ns`
6. 填 `app::ViewState`，`view->draw(state)`

`ViewState` 定义在 `src/app/view.hpp:17-31`，是画面与游戏逻辑之间**唯一的接口**。

`View` 在 `main.cpp:233` 构造：`std::make_unique<app::View>(host->renderer(), host->width(), host->height())`。
`--headless` 时（`main.cpp:221-222`）根本不创建 `host` 和 `view`。

### 输入层现状（本次改动的主要风险点）

`src/platform/input.hpp:8-16`：

```cpp
struct InputEvent {
  enum class Source : std::uint8_t { Keyboard, Touch, Mouse };
  int lane = -1;
  bool down = false;
  Source source = Source::Keyboard;
  std::int64_t event_ns = 0;   // 系统记录事件的时刻
  std::int64_t recv_ns = 0;    // 本进程从队列读出它的时刻
};
```

**没有 x/y 坐标，没有键码。**

`src/platform/desktop/sdl_host.cpp:97-198` 的 `SdlHost::poll()` 现在只处理：

| SDL 事件 | 行为 | 行号 |
| --- | --- | --- |
| `SDL_EVENT_QUIT` | 退出 | 102-104 |
| `SDL_EVENT_KEY_DOWN/UP` | 忽略 `e.key.repeat`；**Esc 直接 `running_ = false` 退程序**（109-111）；`key_lane()`（匿名命名空间，10-18 行）只映射 D→0、F→1、J→2、K→3，其余键丢弃 | 106-125 |
| `SDL_EVENT_FINGER_DOWN/UP/CANCELED` | 按下时用 `lane_at(e.tfinger.x)` 定轨道，记 `fingerID → lane`；抬起时回查同轨道 | 127-153 |
| `SDL_EVENT_MOUSE_BUTTON_DOWN/UP` | 只认左键，忽略 `SDL_TOUCH_MOUSEID`（157 行）；`lane_at(e.button.x / window_w)` | 155-184 |
| `SDL_EVENT_WINDOW_FOCUS_LOST` | 清空手指/鼠标记录 | 186-191 |

**不处理 `SDL_EVENT_MOUSE_MOTION` / `SDL_EVENT_FINGER_MOTION`，鼠标位置完全不上报。** 菜单需要 hover 和点击，就必须补上。

另外，`sdl_host.cpp:25-26` 已经设了：
```cpp
SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
```
所以触摸**不会**同时产生鼠标事件，一次手指点击只会来一个 PointerDown/Up。你在 UI 路径里仍要按现有代码那样过滤 `which == SDL_TOUCH_MOUSEID`（157 行已有先例）。

`lane_at()`（`sdl_host.cpp:79-95`）把窗口横向比例映射到轨道，自己处理了 letterbox 黑边。**这条路径是判定的一部分，不要动它**（见第七节的坐标换算）。

### 依赖现状

- `CMakeLists.txt:66` 链接 `SDL3::SDL3`。
- `cmake/Dependencies.cmake` 里 SDL3 是「系统装了直接用，没装就 FetchContent 拉 3.4.22 源码一起构建」，`harker_add_audio_backends(target)` 用 pkg-config 找 PipeWire / ALSA。
- SDL3 3.4.22 的源码缓存在 `/home/yueangy/.cache/harker/sdl3-official/SDL3-3.4.22/`，可以随时查头文件。
- 本机**没有 `libfreetype-dev`**，所以 SDL3_ttf 那条路要拉 vendored freetype，编译慢且容易在受限网络下失败——这也是本任务选零依赖路线的现实原因。

### 素材现状

`assets/y2k/`（已存在，未被任何代码引用）：

| 路径 | 内容 |
| --- | --- |
| `assets/y2k/icons/win98-icons/icons/*.png` | 1757 张 Win98 PNG 图标 |
| `assets/y2k/fonts/ms-sans-serif/MS Sans Serif.ttf`、`MS Sans Serif Bold.ttf` | Win98 位图风 UI 字体（**点阵字体，11px 最合适**） |
| `assets/y2k/wallpapers/{win98-desktop,y2k-glossy}/` | 桌面背景 |
| `assets/y2k/web-window/98.css/style.css` | **拟物规格的权威参考**，见第四节 |
| `assets/y2k/web-window/98.css/icon/*.svg` | 标题栏按钮、复选框等矢量图标 |

**图标命名有个坑**：文件名形如 `<名称>-<变体号>.png`，后缀是**变体号不是尺寸号**，同一图标的各变体混着 16×16 / 32×32 / 48×48 三种尺寸（实测 16×16 共 647 张、32×32 共 773 张、48×48 共 329 张）。**挑之前必须逐个核尺寸**。

下面这些已实测过尺寸，可以直接用：

| 文件（相对 `assets/y2k/icons/win98-icons/icons/`） | 实测尺寸 | 建议用途 |
| --- | --- | --- |
| `computer_win.png` | 32×32 | 主窗口大图标 |
| `gears-0.png` | 32×32 | Options 大图标 |
| `file_question.png` | 32×32 | About 大图标 |
| `computer-0.png` | 16×16 | Play 小图标 |
| `display_properties-0.png` | 16×16 | Options 小图标 |
| `help_book_cool_small-2.png` | 16×16 | Help 小图标 |
| `shut_down_normal-5.png` | 16×16 | Exit 小图标 |
| `settings_gear-1.png` | 16×16 | 设置齿轮 |
| `soundgrn-0.png` | 16×16 | 音量喇叭 |
| `keyboard-2.png` | 16×16 | 按键 |

**字体许可（发布前必须注意）**：`assets/y2k/fonts/ms-sans-serif/LICENSE.txt` 写的是——
> The FontStruction "MS Sans Serif" by "lou" is licensed under a Creative Commons Attribution Share Alike license (CC BY-SA 3.0)

烘焙出的位图表属于衍生作品，发布时必须保留同样的许可与署名（同目录 `LICENSE.txt` 已在仓库里，README 里也提一句）。

---

## 三、零依赖加载素材的正确姿势（已核实，照做即可）

### PNG 图标：SDL 3.4.22 核心自带 PNG 解码

SDL 3.4.22 **核心**内置 stb_image，提供 `SDL_LoadPNG`：

- 声明：`include/SDL3/SDL_surface.h:714`
- 实现：`src/video/SDL_stb.c:416`
- `SDL_LoadBMP` 同样在核心（同一头文件，符号已确认存在于 `libSDL3.a`）

所以 Win98 的 PNG 图标**原样就能用**，既不需要 SDL3_image，也不需要先转成 BMP：

```cpp
SDL_Surface* surface = SDL_LoadPNG(path);          // 核心 API
if (surface == nullptr) { /* SDL_GetError() */ }
SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
SDL_DestroySurface(surface);
SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);  // 放大到 2× 不糊
SDL_RenderTexture(renderer, texture, nullptr, &dst);  // dst 用逻辑坐标
```

项目的 `docs/presentation-api.md` 8.4 节已经写明了这条路径，沿用即可。**贴图要缓存，不要每帧 `SDL_LoadPNG`。**

### 文字：烘焙位图字体，不需要 SDL3_ttf

MS Sans Serif 本身就是**点阵字体**（readme 明确说「best displayed at a font-size of 11」），所以正确做法是把它烘成 1-bit 字表，而不是拿 TrueType 去渲染：

1. 用 Pillow（本机已装 10.2.0）**离线一次性**把 `MS Sans Serif.ttf` 按 11px 渲染成 ASCII 32–126 的 1bpp 字形，输出一个 `src/app/font_ms_sans.hpp`（每字形记 advance / width / height / x_off / y_off / 位数据），**提交进仓库**。
2. 运行时把这 95 个字形拼成一张 16×6 单元格、每格 16×16 的 atlas（`SDL_Surface` → `SDL_CreateTextureFromSurface` → 一张贴图），绘制时按码点算子矩形 `SDL_RenderTexture`。
3. 这是**一次性数据准备，不是构建依赖**：没有新的 CMake 依赖，没有新的库，产物就是仓库里一份数据文件。干净检出不需要 Python。

**降级**：如果生成脚本跑不通，`font.cpp` 里保留一个用 `SDL_RenderDebugText`（8×8 固定宽 ASCII）的备用实现，界面几何和代码结构完全不变，只是字变丑。

仓库的既有经验（`docs/presentation-api.md` 8.3 节）：**文字和颜色没变时要把贴图缓存下来，每帧新建贴图很浪费**。

### 音效：建议不用

`assets/y2k/sounds/win98/*.WAV` 是**微软版权**（`assets/y2k/README.md` 自己标注了）。菜单阶段本来也没有音频输出（见第七节），不值得为此背版权风险。要按键反馈音就用项目现有的 `src/app/audio_assets.cpp` 合成一个「咔哒」。

### 素材路径怎么在运行时找到

`assets/` 目前不在任何 CMake 目标里。实现一个多级回退：

1. `--asset-dir PATH` 命令行参数（优先级最高）
2. 环境变量 `HARKER_ASSET_DIR`
3. CMake 注入的编译期路径：`target_compile_definitions(harker PRIVATE HARKER_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets/y2k")`
4. `SDL_GetBasePath()` 同级的 `assets/y2k`
5. 相对当前目录 `assets/y2k`

启动时打印一行 `assets: <实际路径>` 便于排错。**图标读不到就画一个 16×16 银灰方块占位，不要崩、不要改变布局。**

---

## 四、拟物的像素级规格（照抄，别自由发挥）

规范来源是 `assets/y2k/web-window/98.css/style.css`（jdan/98.css，MIT）的 `:root` 变量与 `--border-*` 定义。

### 4.1 尺度基准：1 Win98 像素 = 2 逻辑像素（下称 S=2）

逻辑画布固定 1280×720。取 S=2 的理由：
- 11px 的 MS Sans Serif → 22 逻辑像素，正好可读；S=1 会小到看不清。
- 16×16 图标 → 32×32 逻辑像素。
- 与游戏 HUD 现有做法自洽（`view.cpp` 画 16px 字用的是 `SDL_SetRenderScale(2.0)`）。
- **S 必须是整数**：S=1.5 之类会引入非整数缩放把点阵糊掉。

### 4.2 调色板

| 名称 | 值 | 用途 |
| --- | --- | --- |
| 黑 | `#000000` | 文字、硬投影 |
| 窗框黑 | `#0a0a0a` | 斜角最外圈（98.css `--window-frame`） |
| 藏青 | `#000080` | 标题栏渐变起点、选中项底色（`--dialog-blue`） |
| `#1084d0` | 标题栏渐变终点（`--dialog-blue-light`） |
| 失焦渐变 | `#808080` → `#b5b5b5` | `.title-bar.inactive` |
| 青 | `#008080` | 桌面底色（Win98 默认） |
| 灰 | `#808080` | 斜角阴影面（`--button-shadow`） |
| 银 | `#c0c0c0` | 窗口/按钮面（`--surface`） |
| 浅灰 | `#dfdfdf` | 斜角次高光面（`--button-face`） |
| 白 | `#ffffff` | 斜角高光面（`--button-highlight`） |
| 正文 | `#222222` | `--text-color` |
| 标题栏文字 | `#ffffff` 加粗 | `.title-bar-text` |

### 4.3 斜角（bevel）规则 ★ 这张表必须照抄

98.css 的立体感来自**两层 1px 边框**：外圈 + 内圈。CSS 的 `box-shadow: inset` 方向很容易搞反，下面这张表是从 `style.css:52-63` 的变量定义**逐条反推核对过的**，直接用：

| 部件 | 外圈（外 1px） | 内圈（内 1px） | 对应 98.css 变量 |
| --- | --- | --- | --- |
| **窗口外框（凸起）** | 上/左 `#dfdfdf`，下/右 `#0a0a0a` | 上/左 `#ffffff`，下/右 `#808080` | `--border-window-outer` / `--border-window-inner` |
| **按钮（凸起）** | 上/左 `#ffffff`，下/右 `#0a0a0a` | 上/左 `#dfdfdf`，下/右 `#808080` | `--border-raised-outer` / `--border-raised-inner` |
| **按钮按下 / 输入框 / 滑轨（凹陷）** | 上/左 `#0a0a0a`，下/右 `#ffffff` | 上/左 `#808080`，下/右 `#dfdfdf` | `--border-sunken-outer` / `--border-sunken-inner` |
| **默认按钮（OK）** | 在上面「按钮凸起」之外，再外加一圈 1px `#0a0a0a` | — | `--default-button-border-raised-outer` |
| **分组框（蚀刻线）** | 1px 上/左 `#808080` | 1px 下/右 `#ffffff` | 98.css 的 groupbox |

要点：
- **凸起＝左上亮、右下暗；凹陷＝反过来**。这是全部拟物感的来源。
- **按钮和窗口外框不是同一套**：按钮外圈用纯白+黑，窗口外框用浅灰+黑，别混用。
- 按钮按下时**整组斜角翻转**，这是 Win98 按键反馈的全部秘密，不需要额外缩放或发光。
- 实现：一个 `bevel(renderer, rect, kind)` 用 4~8 次 `SDL_RenderFillRect` 画 1px 矩形即可，**不需要线段/三角形 API**。

### 4.4 控件尺寸（单位是 Win98 px，乘 2 得逻辑像素）

| 控件 | 尺寸与细节 |
| --- | --- |
| 标题栏 | 高 18；底色横向渐变 `#000080 → #1084d0`（可用 2px 宽竖条近似，**不要逐像素插值**）；标题文字 Bold 白字，左边距 4；右侧按钮各 16×14，间距 2 |
| 标题栏按钮字形 | 最小化＝6×2 实心黑条；最大化＝9×9 描边方框（顶边 2px 厚）；关闭＝8×7 黑色 X（1px 斜线点阵）。**手绘点阵即可，不需要图标资源**。hover 不变色（Win98 就是不变），按下翻成凹陷；最小化/最大化可画成禁用态（凹陷+灰字形） |
| 按钮 | 默认 75×23；文字居中；焦点＝1px 黑色虚线框，inset 4 |
| 复选框 | 13×13，白底，**凹陷**斜角；勾＝7×7 的 1px 折线（`(0,3)(1,4)(2,5)(3,4)(4,3)(5,2)(6,1)`）；按下时底色从白变 `#c0c0c0` |
| 单选钮 | 12×12 圆形凹陷 + 4×4 黑点 |
| 滑块 | 轨道高 4，凹陷；滑块 thumb 11×21，**凸起** |
| 分组框 | 蚀刻线围矩形，左上角留 6 缺口，标签用 `#c0c0c0` 底盖住缺口 |
| 元素间距 | 8；成组按钮间距 4；窗口内容区内边距 3 |

复选框的勾有现成参考：`assets/y2k/web-window/98.css/icon/checkmark.svg` 是 7×7 黑色 Z 形像素路径，**照它逐像素画**（用填充矩形拼），不要用斜线、不要用字体符号。

### 4.5 文字

- 用烘焙出来的 MS Sans Serif 位图字体，**S=2 绘制**（11px 字体 → 22 逻辑像素）。
- 全部文本对齐到整数逻辑坐标（位图字体在非整数坐标会糊）。
- 标题栏、选中项用 Bold；正文用 Regular。

---

## 五、「向外凸出」的二级窗口：几何定义 ★ 核心效果

这是本次任务的核心要求，请照此实现，不要改成普通模态框，也不要改成"父窗口内部的一块凹陷面板"。

**做法：子窗口跨过父窗口的边框 + 右下 2px 硬投影。**
- 「内部凹陷区域」读起来像在窗里挖了个坑，**没有向外生长的方向感**。
- 「缩放弹出」破坏 Win98 年代感（Win98 菜单是瞬时的）。
- **子窗口的边框线跨过父窗口的边框线**，人眼会立刻读成「它从父窗口里长出来了、搭在外面」——这正是 Win98 级联菜单和属性对话框的视觉语法。再加一层右下硬投影，浮起感立刻成立。

**桌面底色** `#008080`；可以再铺一张 `assets/y2k/wallpapers/win98-desktop/` 里的背景并压暗（可选）。

### 具体坐标（1280×720 逻辑像素，全部逻辑坐标）

| 元素 | 矩形 (x, y, w, h) | 说明 |
| --- | --- | --- |
| 桌面 | (0, 0, 1280, 720) | `#008080` |
| 任务栏 | (0, 664, 1280, 56) | `#c0c0c0`，顶边 1px `#ffffff`；左侧一个 108×40 的 Start 按钮（凸起 + 手绘四色旗标 + 粗体 "Start"） |
| **主窗口（启动菜单）** | **(380, 96, 520, 340)** | 窗口外框斜角（4.3 第一行）+ 内边距 6 |
| └ 标题栏 | (386, 102, 508, 36) | 渐变 `#000080→#1084d0`，标题 "harker"（Bold 白），右侧 3 个 32×28 按钮 |
| └ 客户区 | (386, 138, 508, 292) | `#c0c0c0` |
| └ 菜单项（2×2 网格，每格约 240×140） | 32×32 图标居中 + 标签居中 | Play / Options / About / Exit |
| **子窗口（选项页）** | **(660, 260, 560, 380)** | 见下 |
| └ 硬投影 | 子窗口矩形偏移 (+4, +4)，2px 宽，`#000000` alpha 128 | **画在子窗口之前** |
| └ 子窗口标题栏 | (666, 266, 548, 36) | "Options" + 关闭键（无最小化/最大化） |
| └ 分组框 "Display" | (680, 320, 520, 150) | 蚀刻线 + 标签 |
| └ 复选框 1 / 2 | (692, 346, 26, 26) / (692, 384, 26, 26) | "Show FPS" / "VSync" |
| └ 滑块 | (692, 430, 320, 12)，thumb 22×42 | "Scroll speed" |
| └ 下拉框 | (692, 480, 200, 40) + 右侧 40×40 凸起箭头按钮 | "Theme" |
| └ 下拉列表（点击后向下弹出） | (692, 520, 200, 140) | **跨过子窗口底边 20px**，落在任务栏上方 |
| └ OK / Cancel | (860, 560, 150, 46) / (1040, 560, 150, 46) | OK 是默认按钮（多一圈深框） |

### 凸出量的算术（自己核对一遍）

- 主窗口右缘 = 380+520 = **900**；子窗口右缘 = 660+560 = **1220** → **向右凸出 320px**（画布宽 1280，仍在屏内 ✔）。
- 主窗口下缘 = 96+340 = **436**；子窗口下缘 = 260+380 = **640** → **向下凸出 204px**（画布高 720 ✔）。
- 子窗口左缘 660 落在主窗口内部 280px 处，上缘 260 在主窗口内部 164px 处 → 子窗口**盖住主窗口右下角的一部分边框**，主窗口右边框线（x=900）在 y=260..436 区间被子窗口截断 → 「长出来」的读法成立。
- 强化：**打开 Options 时，主窗口里的 "Options" 菜单项保持按下/高亮态**，直到子窗口关闭——视觉上就是「这个按钮把它顶出来的」。
- 下拉列表则是**第二级凸出**（控件 → 列表），跨过子窗口自己的底边 20px。画面里同时有「窗口→窗口」和「控件→列表」两级向外凸出，把核心交互讲了两遍。

### 其他细节

- 子窗口**可拖动**：按住标题栏拖，投影跟着一起动。拖动范围限制在画布内。
- **点击子窗口外的桌面区域 = 关闭子窗口**（Win98 模态对话框行为）。
- 失焦时子窗口标题栏换成灰色渐变 `#808080 → #b5b5b5`。
- 层级顺序：桌面 → 任务栏 → 主窗口 → 主窗口阴影 → 子窗口阴影 → 子窗口。

### 动效：全部瞬时（0 帧）

| 元素 | 建议 | 理由 |
| --- | --- | --- |
| 按钮按下 | **0 帧**：斜角立刻从凸起翻成凹陷 | Win98 就是瞬时的；这一下翻转恰恰是最强的拟物信号 |
| 子窗口出现 | **0 帧**（瞬时出现） | Win98 级联菜单、属性对话框都是瞬时；加缩放立刻变成「现代 UI」 |
| 硬投影 | 随子窗口瞬时出现 | 浮起感来自硬边阴影，不来自运动 |
| 悬停 | **不改斜角、不加发光**；菜单项反白（`#000080` 底 + 白字） | 反白是 Win98 唯一的交互反馈语言 |

**不要做 1~2 帧的弹出缩放。** 60fps 下只有 2~3 帧，人眼基本看不见，却把年代感毁掉。把预算花在边框像素、字形、图标、阴影上。

---

## 六、菜单内容与状态机

### 状态

```
Startup ──Play/Options/About/Exit──▶ (Playing / Quit)
   │
   └──Options──▶ Options（浮动子窗口）──Esc/关闭键──▶ Startup
```

- `Startup`：主窗口，2×2 网格四个菜单项。
- `Options`：子窗口浮在上面。
- `Playing`：进游戏，走原有 `view->draw(state)` 路径。

### 选项子窗口的内容（纯演示，改了不落盘、不生效）

| 控件 | 类型 | 建议项 |
| --- | --- | --- |
| Master Volume | 滑块 0–100 | 80 |
| Music Volume | 滑块 0–100 | 100 |
| Hit Sound Volume | 滑块 0–100 | 70 |
| Scroll Speed | 滑块 0.5×–3.0× | 1.0× |
| Offset Calibration | 滑块 −100…+100 ms | 0 ms |
| Fullscreen | 复选框 | 未勾选 |
| Show FPS | 复选框 | 勾选 |
| Theme | 下拉框（Normal / Hidden / Mirror） | Normal |
| — | 按钮 | `Restore Defaults` |
| — | 按钮 | `Calibrate Offset`（点一下弹个小提示框，纯装饰） |

滑块要能拖动、点击轨道跳转；复选框要点得动；单选/下拉要能切换。**值变了只是界面上变了。**

这些状态全部是 `Menu` 自己的成员变量。**`ViewState` 一个字段都不用加，`view.cpp` 一行不改。**

### 键盘

- ↑/↓ 在主菜单里移动选中项，Enter/Space 激活。
- 在选项子窗口里：↑/↓ 切换控件，←/→ 调滑块/切单选，Tab 切焦点。
- **Esc 分层**：在选项子窗口里 = 关闭子窗口回主菜单；在主菜单里 = 退出程序；在游戏里 = 维持现状（退出程序）。
- **D/F/J/K 在菜单里不做任何事**（不判轨道）。

---

## 七、输入改造（最小侵入，别把音游判定搞坏）

### 7.1 关键决策：**不要改 `InputEvent`，另开一个 `UiEvent`**

`InputEvent` 是**判定输入契约**：它会流进 `Game::press` → `Session::push` → `Judge::input`，还会被 `--record` 写进回放文件、在 `--replay` 时回放。往里塞 UI 字段，实现者极容易把「菜单点击」当成 lane 事件喂进 `Judge`——那会直接破坏仓库最核心的不变量。

所以**新增独立的 `UiEvent`**，`InputEvent` **一个字都不改**：

```cpp
// src/platform/input.hpp —— 现有 InputEvent 一字不改，新增：
namespace harker::platform {

// 界面用的事件：指针移动、指针按下/抬起、界面按键。
// 它不参与判定，也不进回放文件。
struct UiEvent {
  enum class Kind : std::uint8_t { PointerMove, PointerDown, PointerUp, KeyDown, KeyUp };

  // 界面按键的抽象键位：不把 SDL_Keycode 泄漏到这一层，保持 input.hpp 不依赖 SDL。
  enum class Key : std::uint8_t {
    None, Escape, Enter, Space, Tab, Backspace,
    Up, Down, Left, Right, Home, End, PageUp, PageDown, F1
  };

  Kind kind = Kind::PointerMove;
  InputEvent::Source source = InputEvent::Source::Mouse;
  float x = 0.0f;      // 逻辑坐标（1280x720 空间），已扣掉 letterbox 黑边
  float y = 0.0f;
  Key key = Key::None;
  bool repeat = false;
  std::int64_t event_ns = 0;
  std::int64_t recv_ns = 0;
};
}  // namespace harker::platform
```

`input.hpp` 继续保持 **不 include SDL**（现有属性）。

### 7.2 坐标换算：用 SDL 官方 API，不要自己算黑边

SDL 3.4.22 提供 `SDL_RenderCoordinatesFromWindow(SDL_Renderer*, float window_x, float window_y, float* x, float* y)`（声明在 `include/SDL3/SDL_render.h` 约 1653 行），它会把窗口像素坐标（含 letterbox 黑边和 DPI 缩放）换算成渲染的逻辑坐标。在 `SdlHost` 里加一个私有辅助：

```cpp
bool SdlHost::to_logical(float window_x, float window_y, float* x, float* y) const {
  return SDL_RenderCoordinatesFromWindow(renderer_, window_x, window_y, x, y);
}
```

触摸事件的坐标是归一化的（0..1），要先乘窗口宽高再换算：`to_logical(finger.x * window_w, finger.y * window_h, &x, &y)`。

**不要改 `lane_at()`**（`sdl_host.cpp:79-95`）——它是判定路径的一部分（黑边上的触摸要落到最近的轨道），任何改动都会影响「同一份输入逐音符一致」。菜单坐标走 `to_logical()` 这条独立通道。

### 7.3 `sdl_host.cpp` 的改动

| SDL 事件 | 现有行为 | 新增行为 |
| --- | --- | --- |
| `SDL_EVENT_QUIT` | `running_=false` | 不变 |
| `SDL_EVENT_KEY_DOWN/UP` | Esc→退出；D/F/J/K→lane | **Esc**：发一个 `UiEvent{KeyDown, Escape}`；是否退出由 `escape_quits_` 开关决定（见下）。**D/F/J/K**：仍发 lane 事件（`InputEvent` 不变）。**其余键**（方向键/Enter/Space/Tab…）：发 `UiEvent{KeyDown/KeyUp, Key::…}` |
| `SDL_EVENT_MOUSE_MOTION` | 未处理 | 发 `UiEvent{PointerMove}`（逻辑坐标） |
| `SDL_EVENT_MOUSE_BUTTON_DOWN/UP` | 左键→lane | 保留 lane 事件；**额外**发 `UiEvent{PointerDown/PointerUp}`。`which == SDL_TOUCH_MOUSEID` 的一律丢弃（157 行已有先例） |
| `SDL_EVENT_FINGER_DOWN/UP/CANCELED` | 按 x 分轨道 | 保留 lane 事件；额外发 `UiEvent{PointerDown/PointerUp}`，坐标按上条换算 |
| `SDL_EVENT_FINGER_MOTION` | 未处理 | 发 `UiEvent{PointerMove}`（拖动滑块用） |
| `SDL_EVENT_WINDOW_FOCUS_LOST` | 清 lane 记录 + 回调 | 不变 |

**回调签名**（新增参数带默认值，`tools/touch_probe.cpp` 就不用改）：

```cpp
  using UiHandler = void (*)(void* ctx, const UiEvent& event);
  bool poll(void* ctx, InputHandler on_input, FocusHandler on_focus_lost,
            UiHandler on_ui = nullptr);
```

**Esc 策略**：`SdlHost::Options` 加 `bool escape_quits = true;`，另加一个 setter。菜单阶段由 `main.cpp` 置 false，菜单自己决定「返回上一级」还是「退出程序」；游戏阶段置回 true，**保持「游戏中 Esc 退出」这个既有行为不变**。

**键盘映射**：在 `sdl_host.cpp` 现有的匿名命名空间里加一个 `ui_key(SDL_Scancode)`，把 `SDL_SCANCODE_ESCAPE/RETURN/SPACE/TAB/BACKSPACE/UP/DOWN/LEFT/RIGHT/HOME/END/PAGEUP/PAGEDOWN/F1` 映射到 `UiEvent::Key` 的对应枚举，其余返回 `None`。

### 7.4 「新事件不干扰音游判定」——三道闸门

按强度排序，**三条都要做**：

1. **结构性闸门（最强）**：菜单阶段**根本不创建 `Game`/`Session`**，并且调用
   `host->poll(&menu_ctx, /*on_input=*/nullptr, &on_focus_lost, &on_ui)`。
   lane 事件连回调都进不去，物理上不可能被判定。
2. **时序闸门**：**音频输出在玩家按下 Start 之后才创建**（见 7.5）。这样菜单停留 30 秒也不会让歌曲时间跑到 30 秒、不会把音符全判成 Miss。
3. **防御性闸门（兜底）**：`main.cpp` 的 `Game::press` 第一行加
   `if (lane < 0 || lane >= 4) return;`
   —— 现在 `sdl_host` 已经过滤掉 `lane < 0`，`Judge::input` 也有 `lane < 0 || lane >= chart_.lanes` 的守卫（`judge.cpp:91`），但 `Game::press` 会无条件 `mixer->trigger(click)`（`main.cpp:142`）并把事件写进 `--record` 的回放文件。加这一行把「UI 事件误入判定」的后果彻底堵死。

**补充说明**：`main.cpp:151-161` 的 `on_input` 现在**根本收不到 `lane = -1` 的事件**——`sdl_host.cpp:114-115` 只在 `lane >= 0` 时才回调，`key_lane()` 对非 D/F/J/K 返回 -1 后被丢弃。改造后这条性质继续成立：**UI 走 `UiEvent` 通道，与 `InputEvent` 完全隔离**。

### 7.5 `main.cpp` 的流程重构（关键：菜单在游戏之前）

```
run(opt):
  if (opt.headless || opt.autoplay || !opt.replay_path.empty() || opt.no_menu)
      return run_game(opt, /*host=*/nullptr, /*view=*/nullptr);   // 原逻辑一字不动
  host = SdlHost(); host->init({1280,720,lanes,resizable=true})
  view = View(host->renderer(), 1280, 720)
  menu = Menu(host->renderer(), {asset_root(opt.asset_dir), 1280, 720})
  host->set_escape_quits(false)                                   // Esc 交给菜单
  while (menu->active()):
      host->poll(&menu_ctx, /*on_input=*/nullptr, &on_focus_lost, &on_ui)
      menu->draw()
      if (menu->action() == StartGame) break
      if (menu->action() == Quit)     return 0
  host->set_escape_quits(true)
  return run_game(opt, host, view)                                // 复用同一个窗口
```

**`run_game()` 里必须挪动的一件事**：**音频输出（`make_audio_output`）在 `run_game()` 内部创建**，也就是玩家按下 Start 之后才创建。这样歌曲从 0 开始。

- 现有 `run()` 里的 `host`/`view` 创建要改成「可传入已有实例」；`--seconds` 计时器、`--record/--replay` 逻辑保持在 `run_game` 内。
- 菜单阶段**没有音频** → 菜单无音效。
- **不需要给 `SongClock` 加 pause/reset**：菜单从不与游戏并存。

### 7.6 新增命令行选项

| 选项 | 说明 |
| --- | --- |
| `--menu` | 强制显示菜单（即使 `--autoplay`），便于录屏/截图 |
| `--no-menu` | 强制跳过菜单 |
| `--asset-dir PATH` | 指定 `assets/y2k` 根目录 |

**默认规则：只有纯交互运行（无 `--headless`/`--autoplay`/`--replay`）才显示菜单。** 自动化/回放/机器人运行不能被菜单挡住。

### 7.7 触摸

- 激活语义：**抬起时命中同一个控件才激活**（Win98 按钮行为），滑出控件则取消。
- 触屏目标尺寸：菜单项行高建议 ≥ 88 逻辑像素（S=2 下的 44 个 Win98 单位），触屏上才舒服。

---

## 八、文件落点

| 文件 | 动作 | 职责 |
| --- | --- | --- |
| `src/app/skeuo.hpp` / `.cpp` | 新增 | **拟物绘制原语**：调色板、2px 斜角（凸起/凹陷/窗口框/蚀刻）、硬投影、面板、标题栏、按钮、复选框、单选框、滑块、分组框。只负责「怎么画」，不知道业务 |
| `src/app/font.hpp` / `.cpp` | 新增 | 位图字体：加载字表、建 atlas 贴图、测宽、绘制 |
| `src/app/font_ms_sans.hpp` | **生成后提交** | 由 Pillow 烘焙出的 ASCII 32..126 字形表（regular + bold），文件头写明来源与许可 |
| `src/app/assets.hpp` / `.cpp` | 新增 | 资源根目录多级回退 + PNG 图标加载与缓存 |
| `src/app/menu.hpp` / `.cpp` | 新增 | 菜单状态机（页面栈、选中项、控件状态）+ 布局 + 命中测试 + 绘制 |
| `tools/gen_font.py` | 新增 | 离线字体烘焙脚本（Python + PIL，只在开发期跑一次，产物提交进仓库） |
| `src/platform/input.hpp` | 改 | **新增 `UiEvent`**，`InputEvent` 一字不改 |
| `src/platform/desktop/sdl_host.hpp/.cpp` | 改 | UI 事件路由、`to_logical()`、`escape_quits` 开关、新增 `UiHandler` 回调参数 |
| `src/app/main.cpp` | 改 | 拆成「菜单阶段」+「游戏阶段」，音频延后到 Start 之后创建，新增命令行选项 |
| `CMakeLists.txt` | 改 | 加入新源文件、`HARKER_ASSET_DIR` 宏 |
| `docs/presentation-api.md` | 改 | 补一节「菜单与 UI 事件」（文档是仓库的既有契约，必须同步） |
| `README.md` | 改 | 资源目录、命令行选项、字体许可说明 |

**`src/core/**` 一行不改。** `src/app/view.cpp` 不改（只更新 `view.hpp:33-34` 那句过时注释）。

建议接口（草案，按你的设计调整）：

```cpp
namespace harker::app {

enum class MenuPage { Title, Options, About };
enum class MenuAction { None, StartGame, Quit };

class Menu {
 public:
  struct Options {
    std::string asset_dir;        // assets/y2k 的绝对路径
    int logical_width  = 1280;
    int logical_height = 720;
  };
  Menu(SDL_Renderer* renderer, const Options& options);

  void handle(const platform::UiEvent& event);
  void draw();                    // 每帧一次
  MenuAction action() const;
  bool active() const { return action_ == MenuAction::None; }

 private:
  struct Hit {                    // 命中测试结果
    enum class Kind { None, Item, Button, Checkbox, Slider, Combo, Close } kind = Kind::None;
    int index = -1;
  };
  Hit hit_test(float x, float y) const;
  void layout();                  // 控件矩形只在这里算一次
  // ... 选中项、复选框、滑块、下拉框展开状态等纯外观成员
};
}  // namespace harker::app
```

---

## 九、实施顺序（每一步都能编译通过）

**Phase 0 —— 输入基建**
1. 加 `UiEvent`；`sdl_host` 加 UI 事件路由、`to_logical()`、`escape_quits` 开关。
2. 编译通过，**行为与改动前完全一致**（`ctest` 绿）。

**Phase 1 —— 拟物原语**
3. `skeuo.cpp`：斜角 / 面板 / 标题栏 / 按钮 / 复选框 / 单选框 / 滑块 / 硬投影 / 分组框。
4. `font`：先用 `SDL_RenderDebugText` 验证几何，再接烘焙出来的位图表。

**Phase 2 —— 菜单骨架**
5. `Menu` 状态机（Title 页）+ `main.cpp` 的菜单前置流程 + 音频延后创建 + `--headless/--autoplay` 自动跳过菜单。
6. 键盘可操作，Esc 分层。

**Phase 3 —— 选项页**
7. 子窗口（向外凸出）+ 全部控件 + 硬投影 + 可拖动 + 下拉列表二级凸出。

**Phase 4 —— 素材与打磨**
8. Win98 PNG 图标接进来（`SDL_LoadPNG` 直读，`SDL_SCALEMODE_NEAREST`）。
9. 背景贴图铺底（可选）。
10. hover / 按下 / 禁用 / 焦点态；失焦标题栏变灰。
11. `docs/presentation-api.md` 补章节，README 更新，许可声明。

---

## 十、验收标准

**构建**
- [ ] `cmake -S . -B build && cmake --build build -j` 通过，没有新增 warning（仓库开 `-Wall -Wextra -Wpedantic`）。
- [ ] `ctest --test-dir build` 全绿。
- [ ] `cmake -S . -B build-core -DHARKER_BUILD_GAME=OFF && cmake --build build-core -j && ctest --test-dir build-core` 全绿（证明 `src/core` 未受影响）。
- [ ] `ldd build/harker` 里没有 freetype / SDL3_ttf / SDL3_image。

**功能**
- [ ] `./build/harker` 先出现桌面 + 启动菜单窗口（不是直接进游戏）。
- [ ] 键盘：↑/↓ 移动高亮、Enter 激活、Esc 在选项页返回主菜单、Esc 在主菜单退出程序、游戏里 Esc 仍退出。
- [ ] 鼠标：hover 反白、按下按钮立刻变凹陷、点击生效；点子窗口外的桌面关闭子窗口。
- [ ] 触摸：手指点菜单项有效，一次点击不双触发。
- [ ] 窗口拖拽改变尺寸 → 菜单整体等比缩放、居中不错位；**点黑边区域不误触**。
- [ ] 子窗口的边框线跨过主窗口边框，右下有 2px 硬投影，两个窗口同时可见。

**判定不变性（最重要）**
- [ ] `./build/harker --headless --autoplay --backend null` 能跑完并打印与改动前一致的 result 段（**不出现菜单**）。
- [ ] `--record` 录一段再 `--replay` 回放，判定结果与实时一致。
- [ ] `tests/core_tests.cpp` 里已有的 30/60/120/144/240 Hz 与 50 ms 卡顿回放用例**必须全绿**（这是「逐音符一致」的既有守卫）。
- [ ] 停在菜单 30 秒后按 Start，用 `--record` 验证录出来的第一个事件是第一个音符附近，而不是菜单点击。

---

## 十一、容易做砸的地方

1. **自己实现 letterbox 换算** → 窗口一缩放菜单点击就偏。必须用 `SDL_RenderCoordinatesFromWindow`。
2. **改 `InputEvent` 加 UI 字段** → UI 事件漏进 `Judge`，逐音符一致性直接崩。用独立的 `UiEvent`。
3. **斜角方向搞反** → 立刻不像 Win98。4.3 那张表是核对过的，照抄。
4. **把窗口外框和按钮的斜角混用** → 两者外圈配色不同（窗口用浅灰，按钮用纯白）。
5. **1px 边框在非整数缩放下发虚**：1280×720 拉到窗口尺寸时，1.5× 会让 1 逻辑 px 变成 1.5 设备 px。缓解：斜角本来就是**两层 1px 环**（共 2 个逻辑 px），糊了也还能看出层次；可以给 `SdlHost::Options` 加 `bool integer_scale = false`，用 SDL3 3.4.22 的 `SDL_LOGICAL_PRESENTATION_INTEGER_SCALE` 提供完美像素缩放（1920×1080 窗口下只放大 1×，四周留黑边）——**建议做成选项页里的一个复选框**（正好是纯外观开关，符合约束 6），默认关。
6. **触摸和鼠标重复触发**：`SDL_HINT_TOUCH_MOUSE_EVENTS=0` 已经设了（`sdl_host.cpp:25-26`），但 UI 路径仍要按 157 行的先例过滤 `SDL_TOUCH_MOUSEID`。
7. **菜单开着游戏还在跑判定**：结构上避免——菜单在游戏之前，音频输出在 Start 之后才创建。
8. **每帧 `SDL_LoadPNG` / 每帧建贴图**：图标和文字图集都要缓存。
9. **给窗口弹出加缩放动画**：立刻破坏年代感。Win98 是瞬时的。
10. **改动 `src/core/` 或判定窗口常量**：本项目最重要的一致性约束，不要碰。
11. **命中测试和绘制各写一份常量** → 改了一处忘了另一处。控件矩形必须**只在 `layout()` 里算一次**，绘制和 `hit_test()` 读同一份数据。
12. **渲染状态污染**：`View::text()` 会 `SDL_SetRenderScale`（`view.cpp:62-63`，用完复位 1.0 ✔）。菜单绘制前显式 `SDL_SetRenderScale(renderer, 1, 1)`；贴图一律 `SDL_SCALEMODE_NEAREST`；混合模式保持 `SDL_BLENDMODE_BLEND`。
13. **把微软音效打进产物**：版权风险，见第三节。
14. **字体烘焙没检查**：PIL 渲染的 11px 与 GDI 原版有细微差别，务必逐字检查生成的 `font_ms_sans.hpp`（尤其 `@`、`M`、`W`、`g`），必要时微调 `y_off`。

---

## 十二、产出要求

- 改动集中在上表列出的文件，**`src/core/**` 一行都不要改**。
- 提交前自检：`git diff --stat` 里不应该出现 `src/core/`；`ctest` 全绿。
- 在回复里说明：你改了哪些文件、图标和字体具体用了哪些、哪些 Phase 没做及原因、字体许可（CC BY-SA 3.0）在 README 里怎么写的。
