# Monogatari 规格书的修正

针对 `docs/prompts/monogatari-presentation-prompt.md`（分支 `feature/monogatari-presentation`
的 `4ecee32`）逐条核过代码之后,发现下面七处要么写错了、要么做不到、要么没写清。
每条都给了原文和改法,照着改就行。

核实于 **2026-12-09**,对着 `rewrite/presentation-layer` 的 `f60606f`。

---

## 1. 规格书所在的分支不是它自己声明的基线

**原文**（第〇节第 2 条）:

> **基线分支**：`rewrite/presentation-layer`,头是 `f60606f`。**在这个分支上做,不要从 main 起手。**

这句话是对的。**但规格书文件本身所在的分支不是那个基线。**

`feature/monogatari-presentation` 是从 `57f4dd8`（main）分出来的三个文档提交：

```
4ecee32 提示词:截图方式改成实际存在的 X11 抓屏
1df5cb4 提示词:按上一轮定下的阶段顺序重写,视觉语言换成物语风格
5da7228 提示词:Monogatari 风格的表现层重整
  └─ 父提交 57f4dd8 (main)
```

**它不含 `f60606f`,也不含平面版打歌画面（`82a49ec`）。** 在 `57f4dd8` 上:

| 规格书假设 | `57f4dd8` 的实际 |
| --- | --- |
| `src/app/note_states.cpp` 已做好,不要重做 | **不存在** |
| `Theme::Game` 有 `lane_width` / `lane_gap` / `field_top` | 还是透视那套:`panel_margin` / `road_far_scale` / `key_depth` / `road_camera` |
| `platform::Playfield` 是平面的 | 还是透视的:`vanish_y` / `scale_at(y)` / `lane_at(x, y)` |
| `View` 用 `compute_note_states()` | 还是 `sync_results()` + `note_state_` / `miss_at_` / `tails_` / `results_seen_` |
| 阶段 3 说「删掉透视路面、浮空面板、CRT 扫描线、网点玻璃」 | 那些在 `57f4dd8` 上**还在**（那正是 main 的透视复古版打歌画面） |

规格书第 2.8 节的打歌画面速查（竖直轨道）和阶段 2 第 4 步点名的
`Theme::Game` 尺寸（`lane_width`、`lane_gap`、`field_top`…）,
**只在 `f60606f` 上成立**。

**改法（二选一）**：

- 执行的时候**从 `rewrite/presentation-layer` 起手**,规格书文件照搬 —— 别从
  `feature/monogatari-presentation` 起手;
- 或者把 `feature/monogatari-presentation` rebase 到 `rewrite/presentation-layer`,
  让「带规格书的分支」和「基线分支」是同一个。

> 顺带:`rewrite/presentation-layer` 现在是 `f0c2478`(多了离屏截图工具),
> 头已经不是 `f60606f` 了。规格书里所有 `git diff --stat f60606f..HEAD` 仍然成立
> —— `f60606f` 是祖先。

---

## 2. `Font::measure` 对 CJK 双倍缩放 —— 加字距之前必须先修

**这是阶段 0 第 2 步的前置条件。不先修,加上去的字距是错的。**

`src/app/font.cpp`：

| 位置 | 代码 | 缩放次数 |
| --- | --- | --- |
| `font.cpp:122` | ASCII 分支加**未缩放**的 `advance` | 1（在结尾 `:130` 乘 `scale`）✓ |
| `font.cpp:127` | CJK 分支加 `cjk_->advance * scale * cjk_scale_` | **2**（结尾 `:130` 又乘一次 `scale`）✗ |
| `font.cpp:125` | 大 CJK 分支加 `cjk_big_->advance * scale / 2.0f` | **2** ✗ |

对照绘制那一边,`font.cpp:195` 是 `unit = scale * cjk_scale_`,`font.cpp:206` 是
`w = advance * unit` —— **只乘一次**。

**结果:`scale != 1` 时,`measure` 给 CJK 的宽度正好是实际绘制宽度的 `scale` 倍。**

**现在已经看得见**:

- 菜单用 `kMainScale = 2.0f`（`menu.cpp:57`）和 `kSubScale = 2.0f`（`menu.cpp:62`）；
- `Menu::bar_text`（`menu.cpp:829`）用 `mono_->measure(text, scale)` 居中
  → **中文菜单项在选中条里向左偏了整行宽度的一半**；
- `menu.cpp:1044` 右对齐的背景页计数、`menu.cpp:1217` 截断下载信息,同样错。

**改法**:CJK 分支改成加**未缩放**的 `advance`,把 `scale` 统一留在结尾。
加 `spacing` 时按 advance 加,这个 bug 会把错放大,必须先修。

---

## 3. 阶段 0 第 4 步的验收和「app_tests 不链 SDL」冲突

**原文**（阶段 0 第 4 步）:

> 4. 补 `tests/app_tests.cpp`:给新加的 `append_polygon` / `append_line` 加几何测试（多边形顶点顺序、细线端点、字距的宽度）。

**做不到**:`harker_app_tests` 只链 `harker_core`（`CMakeLists.txt:108`）,而
`paint.hpp:3` 是 `#include <SDL3/SDL.h>`,`append_*` 的入参是
`std::vector<SDL_Vertex>&` —— 要测它们就得把 SDL 类型引进测试目标。

**而 `app_tests` 不链 SDL 是有意的**:README 里那个 core-only 构建
（`-DHARKER_BUILD_GAME=OFF`）是为了在没有 SDL 的机器上也能构建和测试。

**改法**:把**形状的数学部分**抽成不依赖 SDL 的头,比如 `src/app/geometry.hpp`,
只用 `struct Vec2`;`paint.hpp` 的 `append_polygon` / `append_line` 负责把 `Vec2`
转成 `SDL_Vertex`。这样几何测试留在 `app_tests` 里,不用 SDL。

`append_line` 要能画斜线,顶点必然是 SDL 类型 —— 同一个理由,同一个解法。

---

## 4. 阶段 0 第 1 步的命名会撞车

**原文**（阶段 0 第 1 步）:

> 1. **Theme 拆「颜色 / 几何」**:颜色和几何尺寸现在是混在 `Theme` 里的。拆成两组结构（比如 `Theme::Color` 和 `Theme::Metrics` / `Theme::Game`）,让「换配色」和「改布局」是两处独立的改动。**这一步是纯搬移,不许改任何一个数值。**

**`Theme::Metrics` 已经存在**（`theme.hpp:163`,那一组共用尺寸）。照抄会撞名。

**改法**:几何那组用新名字,比如 `Theme::Layout`;颜色那组 `Theme::Color`。

---

## 5. `Paint::clip` 不是死代码

**原文**（第八节第 6 条）:

> 6. **死代码**:`Screen::modal()`、`Environment::has_modal()`、`Paint::clip`。阶段 4 删。

**`Paint::clip` 现在在用**:`view.cpp:153` 是 `paint.clip(&field_rect)`,
`view.cpp:244` 是 `paint.clip(nullptr)`。

前两个确实是死代码(`Screen::modal()` 定义了、`Overlay` 覆盖了,但**没有任何地方调用**;
`Environment::has_modal()` 零引用)。`Paint::clip` 不是。

**改法**:第八节第 6 条改成 ——

> 6. **死代码**:`Screen::modal()`（`Overlay` 覆盖了它,但没有任何地方调用）、
>    `Environment::has_modal()`（零引用）。阶段 4 删。
>    `Paint::clip` **不是死代码,`view.cpp` 现在还在用**。删它的理由是它是 renderer
>    的全局状态:没有栈、没有作用域,调用方必须手工配对还原。阶段 3 重写打歌画面时
>    不要用它,阶段 4 再连同 `Paint::clip` 一起删。

---

## 6. 截图方式:离屏工具现在在仓库里,不用 X11 抓屏

**原文**（第六节开头）:

> 一张截图（截图用 X11 抓屏,需要一个 X 显示;做法见 `docs/prompts/win98-pause-prompt.md` 第三节的 `xwininfo` + `ffmpeg -f x11grab`）、

**这个改法是基于一个误解**:`4ecee32` 的提交信息说「之前写的 `build/shot` 工具在仓库里
并不存在(记忆里抄来的),会指给模型一个假指针」。**工具确实存在**,只是它在
git 忽略的 `build/shot/` 里,换一台机器就找不到了。

**现在它进仓库了**（`rewrite/presentation-layer` 的 `f0c2478`,`tools/shot/`）:

```sh
cmake --build build --target harker_shot
mkdir -p build/shot/out
SDL_VIDEODRIVER=offscreen ./build/harker_shot build/shot/out
```

出 21 张:打歌画面的十种状态 + 菜单的每一页。**不开窗口、不需要 X 显示、
不往用户的桌面上弹东西**,慢机器和无显示器的机器上都能跑。

**改法**:第六节那段换成 ——

> 一张截图（用 `harker_shot` 离屏出图,不开窗口、不需要 X 显示;
> 做法见 `tools/shot/README.md`:先 `cmake --build build --target harker_shot`,
> 再 `SDL_VIDEODRIVER=offscreen ./build/harker_shot build/shot/out`）、
>
> **不要用 X11 抓屏**:那要 X 显示、要 ffmpeg,而且会把窗口弹到用户的桌面上。

顺便:每一阶段交图之前,先跑一遍这个工具,**把改之前的基线图存下来**,
改完之后跑一遍对比 —— 这是最便宜的验收。

---

## 7. `ViewState` 搬家之后住哪,没写

**原文**（第五节）:

> `ViewState`（`src/app/view.hpp` 里的定义）**字段和语义都不许改**。

**原文**（第四节目录）:

> ```
>   src/app/view.*               阶段 3（挪进 game/ 后删）
> ```

`view.hpp` 一删,`ViewState` 的家就没了 —— 而 `app.cpp` 天天用它。

**改法**:第四节目录里加一行,并且第五节改成 ——

> `ViewState` 和 `ViewSettings` 一起挪进 `src/app/game/view.hpp`
> （`src/app/view.hpp` 阶段 3 删掉）。**字段和语义都不许改。**

`app.cpp` 的 include 跟着改,这是 `app.cpp` 在这一轮**必须**动的地方之一
（第五节说 `app.cpp` 改动不超过 100 行,这条算在里面）。

---

## 附:核过没问题的几条

- **硬约束 2「不修改 `src/platform/**`」是对的,而且理由也写对了** —— `Playfield` 住在
  platform 层是因为输入也要用它。搬到 `src/app/` 会让平台层反过来依赖表现层。
- **第八节第 4 条「`skeuo` 里那套 Win98 真控件是整组死代码」是对的** —— 菜单用的是
  终端 ASCII 假控件,`draw_checkbox` / `draw_radio` / `draw_slider` /
  `slider_track` / `slider_thumb` 外部调用者确实是 0。
- **第八节第 7 条的性能数字是对的** —— 真实显卡下打歌画面约 7 ms/帧、菜单 3D
  10–16 ms;`d167913` 那个「软件渲染下菜单 85 ms/帧」是没有 GPU 的情况。
- **阶段 3 的判定数对照要求是对的**,而且现在有基线值可以照:
  `./build/harker --headless --autoplay --backend null` 现在的输出是
  `judged 59 / 59, perfect 59, great 0, good 0, miss 0, score 1000000`。
  改完之后这四个数必须一模一样。
