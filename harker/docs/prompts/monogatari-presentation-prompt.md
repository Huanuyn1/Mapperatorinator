# 提示词：给 MiniMax 编码代理 —— Monogatari（物语）风格的表现层重整

> 本文整段复制给 minimax m4 即可。
> 里面的接口、文件路径和命令都标了出处，可以直接核对。本文核实于 **2026-12-09**。
> 仓库里另有两份相关的旧规格（`docs/prompts/game-screen-design-prompt.md`、
> `docs/prompts/win98-menu-prompt.md`），那两份描述的是**已经被本任务推翻**的方向，
> 只作历史参考，不要照着做。

---

## 〇、起手四件事

1. **仓库**：`/home/yueangy/项目/harker`（C++20 / SDL3 核心，四键下落式音游）。
2. **在哪个分支上做：`feature/monogatari-presentation`。**
   这个分支 = 基线 `rewrite/presentation-layer`（头 `66018fa`，`f60606f` 是它的祖先）
   **加上这份规格书**。基线里已经有：
   - 平面（竖直）打歌画面，左右各两轨、中间留缝；
   - 滑动换轨的触摸输入（手指滑过轨界 10 像素才换轨）；
   - `Paint` 的**批处理形状原语**（`append_rect` / `append_fade` / `append_rounded` /
     `append_rounded_frame`，往 `std::vector<SDL_Vertex>` 里加，最后一次 `geometry` 提交）；
   - Noto Sans CJK SC Bold 烘好的三张平滑图集（HUD 22 / 判定 48 / 连击 96）；
   - `src/app/note_states.{hpp,cpp}` 的 `compute_note_states()`：判定结果到画面状态的
     **纯函数**（不跨帧缓存，见第八节第 1 条，别把它改回去）；
   - `tests/app_tests.cpp` 和 CMake 目标 `harker_app_tests`（**不需要 SDL** 的 app 层测试线）；
   - `tools/shot/` 和 CMake 目标 `harker_shot`（离屏截图工具，见第六节）。

   **不要从 main 起手** —— main 上没有 `note_states`、没有平面版打歌画面，
   `platform::Playfield` 还是灭点射线那套（没有 `lane_gap` / `field_top`），
   `Theme::Game` 还是透视那套（`panel_margin` / `road_far_scale` / `key_depth`）。

   **如果 `rewrite/presentation-layer` 在你开工之后又有了新提交**（别的会话可能在往那儿
   提交），先 `git merge rewrite/presentation-layer` 再动手，别在落后的基线上做。
3. **分阶段做**，每阶段跑完该阶段的验收命令再进下一阶段。**每阶段结束时停下来报告**，
   报告内容见第六节。**阶段 1 之前不要写任何屏幕代码。**
4. **`CMakeLists.txt` 里列的是显式的源文件清单，不是 glob。** 新建或删除源文件**必须**同步改
   `CMakeLists.txt` 里 `add_executable(harker ...)` 那一段，否则链接不上。

---

## 一、目标

把整个表现层重整成 **Monogatari（物语）风格**：纯色块、硬边、**没有渐变、没有阴影、没有圆角、
没有拟物**，全程序一个朱红强调色，其余只有灰阶。菜单、暂停/结算浮窗、打歌画面三处用**同一套**
视觉语言。顺带把 3D 桌面拆掉。

这个方向替代现在仓库里的两套视觉语言：Win98 拟物（菜单、浮窗、3D 桌）和 fluXis 平面
（打歌画面）。两套都不要了。

「物语风格」在这里具体指什么，第 2 节逐条给死。**不要自由发挥**——第 2 节是规格，不是灵感。

---

## 二、视觉规格（照着做，不要改）

### 2.1 一句话

**画面 = 若干实心色块 + 硬边几何 + 一行大字 + 一个朱红。** 没有质感，没有厚度，没有光。

### 2.2 色板（唯一的颜色真源）

全部写进 `src/app/theme.hpp`。**屏幕代码里不许出现任何颜色字面量**，颜色只能从
`Frame::theme` 读。

| token | 值 | 用途 |
| --- | --- | --- |
| `canvas` | `#1a1033` | 全屏底色（深紫黑） |
| `canvas_block` | `#4a1f5e` | 背景那块斜切的大色块（见 2.8） |
| `canvas_alt` | `#241548` | 分区块、列、卡片底 |
| `canvas_deep` | `#0a0518` | 压暗区（判定带、浮窗背后的遮罩） |
| `rule` | `#3a2a5c` | 1px 分隔线、边框 |
| `ink` | `#f2f2f0` | 正文、标题 |
| `ink_dim` | `#9d92c8` | 次要文字、单位、数字 |
| `ink_faint` | `#6b5f96` | 禁用、占位、空目录提示 |
| `accent` | `#e8443a` | 朱红：选中项、主行动、进度条填充、**MISS** |
| `accent_dim` | `#a32e26` | 朱红的压暗档（禁用态主行动） |
| `lane_fill` | `#171226` | 轨道底 |
| `lane_rule` | `#2a2145` | 轨道分隔线 |
| `note[0..3]` | `#5b8fd9` `#4fa85c` `#d9a441` `#a86fd0` | 四轨的音符色：蓝 / 绿 / 琥珀 / 紫 |
| `note_missed` | `#3a3350` | 漏击的音符 |
| `grade_perfect` | `#ffffff` | PERFECT：最亮 |
| `grade_great` | `#b0aac8` | GREAT |
| `grade_good` | `#6b6288` | GOOD |
| `grade_miss` | `#e8443a` | MISS（就是 `accent`） |

**判定色用亮度分层，不用四个饱和色。** PERFECT 最亮（白）→ GREAT → GOOD 依次变暗，
MISS 是**唯一的彩色**（朱红）。好处：命中闪色直接用判定色，一套系统；而且不会和
音符色撞。

**关于四轨色**：物语系列是「一套有限的高饱和色并置」（每集一套），不是「只有黑白加一个红」。
本项目四轨必须一眼分开（双拇指触屏），所以轨道的**底**用灰阶（`lane_fill`），**音符**用上表
四个饱和色（蓝 / 绿 / 琥珀 / 紫），其余一律灰阶。**朱红不参与当音符色**——朱红是
「系统色」：选中、主行动、MISS、进度条。第一轨不是朱红，别把它做成朱红。

### 2.3 形状与排版

- **圆角一律为 0**。直角、斜切角、硬边。
- **没有阴影**。层次靠色块的明暗差（`canvas` → `canvas_alt` → `accent`），不靠投影。
- **没有渐变**。`append_fade` 只允许用在两处：碎裂碎片的消失、命中闪光往回退的那一下；
  其余任何地方都不许用。碎片缩小是**缩放**，不是颜色渐变。
- **分隔用 1px 细线**（`rule` 色），不是凹槽、不是斜角、不是双线。
- **斜切角**：菜单选中块、主按钮的右端切一个 45° 斜角（平行四边形），用 `geometry` 画。
- **三角形**：选中标记、页面指示、碎片，一律实心三角（用几何画，不用字形 `▶`）。
- 布局靠**对齐和留白**，不靠卡片阴影和圆角容器。

### 2.4 文字与字距

- **不加任何新的字体文件**。仓库里现有的资产只许用，不许新增（新增第三方字体 = 新增许可证
  承诺，本任务不做）。
- 用哪张图集，**已经有的六张脸**（`Resources` 的 `Face` 枚举：`Mono` / `Bold` / `Regular` /
  `Hud` / `Judge` / `Combo`）：

  | 用途 | 用哪张 |
  | --- | --- |
  | 菜单的 ASCII（菜单项、页标题） | `Resources::mono()`（等宽 11 像素） |
  | 菜单的汉字 | `Resources::regular()` / `bold()` 带的 CJK 图集 |
  | 打歌画面的 HUD、曲名 | `Resources::hud()`（Noto 22 像素，平滑） |
  | 判定字（PERFECT / GREAT…） | `Resources::judge()`（Noto 48 像素） |
  | 连击的大数字 | `Resources::combo()`（Noto 96 像素） |

  **不要**把 11 像素的等宽图集放大来当大标题——那是点阵，放大是糊的。用 `hud()` / `combo()`
  这些已经是目标尺寸的平滑图集。
- **字距是这次的关键**。`Font::draw` 和 `Font::measure` 现在没有字距参数，要加一个
  `float spacing = 0.0f`（**默认值 0**，现有调用行为不变）。加完以后：
  - 菜单项用 **0.35em** 字距，全大写（`P L A Y`）；
  - 标题用 **0.3em** 字距，全大写；
  - 正文用 0。
  - 字距不能增加绘制调用次数：一行字仍然是一到两次 `geometry`。
  - 字距按**该字体的 advance** 加，不要按固定像素——等宽图集和 Noto 的 advance 不一样。
- 标题和菜单项的**基线对齐**要准：不同字号的字块用同一个左边界，不要各自居中。

### 2.5 动效原则：硬切

物语的动效是**硬切**，不是缓动。**全程序不用缓动曲线**：

- 不做淡入淡出（颜色直接换）；
- 不做弹性、不做回弹、不做过冲；
- 位置变化用**线性插值**（匀速），且时间很短（≤ 300ms）；
- 页面切换是**整页硬切**，不做滑动。

唯一允许的「软」的东西是**碎裂碎片**的缩小消失。

### 2.6 卡片碎裂（招牌动作，必须做）

Monogatari 最出名的标志动作：**选中的东西裂成碎片飞散**。

- **触发**：在主菜单里选中一项并确认（`activate`）。
- **表现**：被选中项的那块实心色块（朱红块）被切成 **4–8 个凸多边形碎片**，各自沿不同方向
  **匀速**向外飞，同时**线性缩小**到 0，**260ms** 内全部消失。
- **切法**：用 2–3 条随机折线把矩形切成若干凸多边形。随机必须用**固定种子**，
  每次播放的碎片形状一样（可复现）。
- **提交**：碎片每帧更新顶点，整帧**一次 `geometry`** 提交。
- **期间**：碎裂播放时输入锁定 260ms；碎裂结束前不切换页面。
- **音效**：复用现有的 chime（`ui_mixer_`），**不新增音频资产**。

### 2.7 明确禁止清单

做之前对一遍。下面这些**一律不许出现**：

| 禁止 | 现在在哪 |
| --- | --- |
| Win98 斜角 / 立体边 / 凹槽 | `src/app/skeuo.*` 整个文件删除（阶段 2） |
| 磷光终端 / 扫描线 / 网点玻璃 | `Resources::dither()`、`Resources::scanlines()` 删除（阶段 2） |
| 3D 桌面 / 相机 / 软件 3D | `src/app/retro3d.*`、`src/app/desk_view.*` 整个文件删除（阶段 1） |
| 渐变（除碎裂/命中衰减） | `Paint::gradient` 删除（阶段 2，它最后一个使用者是 `skeuo.cpp`） |
| 圆角 | `append_rounded*` 删除（阶段 3，它最后一个使用者是 `view.cpp`） |
| 阴影 / 发光 / 模糊 | 新代码里不许有 |
| 拟物材质、贴图化的按钮 | —— |
| 桌布壁纸 | 壁纸功能整体删掉（阶段 2） |

### 2.8 各屏速查

下面的 ASCII 是**构图示意**，不是像素稿。照这个构图做。

**主菜单**（全屏，不用子窗口）

```
                        ▒▒▒▒▒▒▒▒▒▒▒▒▒
  H A R K E R         ▒▒▒▒▒▒▒▒▒▒▒▒▒▒
  ──────────────    ▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒
                   ▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒
  ▐██████████████▌ ▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒
  ▶  P L A Y       ▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒
     O P T I O N S ▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒
     L I B R A R Y▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒
     Q U I T      ▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒

  ─────────────────────────────────────────
                                1.0   中文 / EN
```

- **背景**：整块 `canvas`。右上角切出一个**直角三角形**的 `canvas_block` 实心色域，
  三个顶点是 `(1280,0)`、`(760,0)`、`(1280,380)`，斜边是一条**直线**（不是曲线、
  不是一串小方块拼的锯齿）。斜边压住标题区的一角。
- 左上角标题（`ink`，大字 + 0.3em 字距），下面一条 1px `rule` 细线。
- 菜单项在左侧，四行，间距 64px。选中的那一项：底下一条朱红实心块 + 块右端斜切角 +
  左侧一个朱红三角。**未选中的项没有底色**（不要每项都套一个容器）。
- 右下角：版本号和当前语言（`ink_dim`，**只是显示，不可点**；语言在选项页里切）。
- 底部一条 1px `rule` 细线通栏。

**选项页**（整页硬切换，不叠窗）

```
  O P T I O N S                              ← 返回

  ▐██████████████▌
  ▶  M A S T E R   V O L U M E      80 %
     M U S I C   V O L U M E        80 %
     H I T   S O U N D   V O L      70 %
     S C R O L L   S P E E D      1.0 ×
     O F F S E T   C A L I B R A T I O N   +0 ms

     ☑ F U L L S C R E E N
     ☑ S H O W   F P S
     ● N O T E S   N O R M A L     ○ H I D D E N
     ● E N G L I S H              ○ C H I N E S E

  [  K E Y   B I N D I N G S ]   [  R E S T O R E ]   [  C A L I B R A T E ]
```

- **控件清单照现在的来，只去掉两个**：
  - 滑块 5 个：Master Volume / Music Volume / Hit Sound Volume / Scroll Speed /
    Offset Calibration（**第 6 个「3D Quality」删掉** —— 3D 桌面没了，它没有意义）；
  - 复选框 2 个：Fullscreen / Show FPS；
  - 单选框两组：Notes（Normal / Hidden）、Language（English / Chinese）；
  - 按钮 3 个：Key Bindings / Restore Defaults / Calibrate Offset
    （**「Background」删掉** —— 壁纸功能整体删除）。
- 滑块：1px 轨道 + 一个 11×21 的实心方块滑钮（**方块，不是圆角胶囊**）。
- 复选框/单选框：13px 见方框，朱红填充表示选中（**不是打勾图标**，除非图集里有）。
- 按钮：朱红实心块（主）/ `canvas_alt` 实心块（次），白字，**直角**，右端斜切角。
- 三个按钮横排一行，间距 24px。

**软盘库**（从 3D 桌面搬过来）

```
  L I B R A R Y                              ← 返回

  ▐██████████████▌  demo.osz   ▪
     demo.wav
     song2.osz     ▪

  ▓▓▓▓▓▓▓▓▓▓░░░░░░░░░░░░░░░░░░░░░  1 / 3
```

- 文件名列成**一列大块**，选中项朱红块。
- `.osz` 后面标一个小的实心方块（`▪`，`accent` 色）表示「有谱面」，`.wav` 没有。
- 翻页条是**实心矩形条**：朱红填充段 + `canvas_alt` 底槽（**不是方块字符**——
  这一条不要用 `█` `░` 那种字符画，那是终端时代的做法）。
- 删除一个文件要**两击**（第一下把按钮变成「确认删除」，几秒后自动还原）。

**改键台**（从 3D 键盘搬过来，这是删掉 3D 后必须重建的功能）

```
  K E Y   B I N D I N G S                    ← 返回

        ▐█████▌  ▐█████▌   ▐█████▌  ▐█████▌
            D        F        J        K
```

- 四列，每列一个**实心方块键帽**，块上印键名，块的底色 = 那一轨的 `note` 色。
- 点一个键帽 → 进入「等一个物理键」状态 → 玩家按下的键显示在块上。
- 键位改动走现有的 `Menu::keymap_changed()` / `accept_keymap()` / `refuse_keymap()` 流程，
  **不要自己写配置文件**。
- **触屏用户没有物理键可按**：这一页对触屏**不可用**（照现在 3D 键盘的样子做就行，
  它一直是面向桌面的）。触屏用户改键位走 `harker.conf` 的 `[keys]` 节。
  不要为触屏另发明一套手势绑定。

**下载 / 生成进度**（整页）

这一页有**三种状态**，都由现有的 `Menu` 接口驱动（`show_download` / `set_download_progress` /
`show_download_error` / `close_download`），**读盘的逻辑一个字不用改**。

```
  L O A D I N G                                ← 取消

  ▓▓▓▓▓▓▓▓▓▓▓▓▓░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░

  reading demo.osz
```

- **状态一：读包**（`.osz` 已经有谱面）。标题是 `LOADING`，下面一行是文件名。
  **读包没有进度**（`fraction` 一直是负的），所以进度条上跑的是一条来回走的**方块**。
- **状态二：生成谱面**（选的是散 `.wav`，要现生成一张谱面）。标题是 `GENERATING`，
  进度条是朱红实心条 + `canvas_alt` 底槽（**矩形**），百分比拿得到就写百分比。
  底下那行是**生成器自己说它在干什么**（`download_stage_`，会变）。
  **生成完会把那个散 `.wav` 删掉、换成 `.osz`** —— 这是现在的行为，不要改。
- **状态三：出错了**。**这一页留在原地**，显示为什么出错，直到玩家按了按钮。
  错误那行用 `accent`（朱红），不是 `ink_dim`。出错时**没有进度条**，只有那个按钮
  （这时按钮的文案是「返回」，不是「取消」）。
- 「取消」按钮：**生成过程中**按它会停掉生成（`cancel_requested_` → `worker_cancel_` →
  工作线程退出）。**别把取消做成真的「杀掉线程」**——线程要自己退出，界面不能卡住。
- 进度拿不到时（`fraction < 0`）只显示一条来回走的**方块**（不是旋转菊花）。

**暂停浮窗**（叠在游戏画面上）

```
       ▐██████████████▌
       ▐   P A U S E D  ▌
       ▐              ▌
       ▐  [ RESUME ]  ▌
       ▐  [ QUIT   ]  ▌
       ▐██████████████▌
```

- 一块 `canvas_alt` 实心块（**不是 Win98 窗框**，没有标题栏、没有系统按钮），
  `canvas_deep` 遮罩盖住后面的游戏画面。
- 按钮竖排。

**结算浮窗**（叠在游戏画面上）

```
       ▐██████████████▌
       ▐   R E S U L T  ▌
       ▐              ▌
       ▐   98 7 6 5 4  ▌   ← 分数，大字
       ▐   M A X  C O M B ▌
       ▐              ▌
       ▐  [ CONTINUE ] ▌
       ▐██████████████▌
```

**打歌画面**

```
  ▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░  ← 进度条（朱红）
  SCORE 0012450   PERFECT 92   GREAT 7   GOOD 1   MISS 0
  ──────────────────────────────────────────────────────
                                                            ← 顶部 HUD 一行
  ║          ║          ║          ║
  ║          ║          ║          ║   ← 四条竖直轨道，底色 lane_fill
  ║          ║          ║          ║      分隔线 lane_rule，1px
  ║    ▐███  ║    ▐███  ║          ║   ← 音符：实心色条，直角
  ║          ║          ║          ║
  ║          ║          ║          ║
  ═══════════╪══════════╪══════════╪═════════════════  ← 判定线，1px ink
  ║          ║          ║          ║   ← 判定带，底色略亮
```

- 音符 = **实心矩形**，硬边，**不是圆角长条**。长按 = 同色实心柱。
- 判定线 = 1px 白线，**不是判定框**（`receptor` 那套圆角框删掉）。
- 命中 = 该轨的**判定带整条闪成这一次的判定色**（PERFECT 闪白、MISS 闪朱红），
  **120ms 线性退回**。**不做扩散的圈** —— 圈扩开是慢的、软的，和硬切风格打架。
- 连击 = 屏幕中间的大号白字（Noto 96 图集），下面一行小字 `C O M B O`（0.35em 字距）。
- 判定字（PERFECT / GREAT / GOOD / MISS）在连击下面，用第 2.2 节的**四个亮度层级**
  （白 → 浅灰 → 暗灰 → 朱红），不要渐变。
- 顶部 HUD 一行：左边分数和时间，中间四种判定计数，右边曲名。全部 `ink` / `ink_dim` 两档。

---

### 2.9 打击感（这是硬指标，不是锦上添花）

**时机已经是对的**，不用重做：命中闪光是跟着**判定发生的时刻**走的
（`note.time + delta`），不是跟着「音符到判定线」走的。玩家早按 30ms，闪光就早 30ms。
所以要做的是**强度和形状**。

**物语风在这件事上是加分**：硬切（瞬间变）比淡入淡出有力得多。但前提是别做成柔和的扩散圈。

下面四条**都要做**：

**① 命中即碎**（最有力）

命中的音符块**裂成 4–6 片炸开**，**60–90ms** 内消失。**直接复用 `ui/fracture`** ——
菜单的卡片碎裂和打歌的音符碎裂是同一个动作语言，一次实现两处用。
碎片要**跟着判定色**（PERFECT 碎成白色的片）。

**② 冲击帧的实心色块**（最硬，最便宜）

命中的那一帧，在判定线上画一个**比音符更宽的实心块**（横向铺满那条轨），
**只画 2 帧（~33ms）就消失**。是「出现 → 消失」，不是渐隐。

**③ 判定带整条闪**

第 2.8 节那条。**120ms 线性退回**（不是 220ms，不要缓动曲线）。

**④ 连击数字被敲一拳**

命中时连击数字**瞬间放大 1.15 倍**，**80ms** 内**线性**收回。
不是弹跳、不是回弹 —— 是「被锤了一下」。

**可选（要更猛再做）**：

**⑤ 画面边缘闪**。命中时画布四边内缩 2px 的一圈朱红，**2 帧**。
**必须节流**：同时按两个键（和弦）时会闪两次，画面抽搐。所以按 60ms 的时间窗节流，
四轨同时命中只闪一次。做这条之前先确认 ①–④ 已经到位。

**硬约束**：

- 全部**硬切**，**不许用缓动曲线**。位置用线性插值，缩放用线性插值。
- 闪光的**起点是判定时刻**（`note.time + delta`），不是 host 时钟的当下。
- 这些反馈**只在打歌画面里**，判定逻辑一个字都不许改（`src/core/**` 不动）。

---

## 三、硬约束（每条都带验收命令）

违反下面任何一条，这个任务就没做完。

1. **不修改 `src/core/**` 任何文件。** 判定走整数微秒、判定窗口、回放一致性是本项目最核心的
   正确性约束。

   ```sh
   git diff --stat f60606f..HEAD -- src/core/     # 必须为空
   ```

2. **不修改 `src/platform/**` 任何文件。** 轨道几何和触摸映射沿用基线分支的现状
   （`platform::Playfield`、`make_playfield()`、`SdlHost` 的事件处理）。画面和输入继续共用
   `make_playfield()` 算出来的几何，两边不许各自算一遍。

   ```sh
   git diff --stat f60606f..HEAD -- src/platform/   # 必须为空
   ```

   （`Playfield` 住在 `src/platform/` 是因为平台的输入代码也用它。搬到 `src/app/` 会让
   平台层反过来依赖表现层，层级就倒了。**不要搬。**）

3. **不新增任何构建依赖。** 只用已经链接的 SDL3 核心。禁止 SDL3_ttf / SDL3_image /
   SDL3_mixer，禁止改 `cmake/Dependencies.cmake` 里 SDL3 的 FetchContent 段。

4. **不改变判定语义。** 菜单引入的新事件**不得**进入 `Session` / `Judge` 路径。
   「同一份输入在任何机器上逐音符一致」是硬指标。

   ```sh
   ctest --test-dir build && ctest --test-dir build-core
   # build 里一次跑全四个测试：harker_core_tests / harker_config_tests /
   # harker_generator_tests / harker_app_tests（最后一个不需要 SDL）
   ./build/harker --headless --autoplay --backend null    # 必须跑完
   ```

   改完打歌画面后，**自动播放的判定数必须和基线一模一样**。基线是：

   ```
   judged   59 / 59
   perfect  59   great 0   good 0   miss 0
   score    1000000   max combo 59
   ```

   报告里把改前改后的数并排贴出来。

5. **屏幕文件里不出现 `SDL_Render*`。**

   ```sh
   grep -rn "SDL_Render" src/app/menu/ src/app/game/ src/app/overlay/ src/app/ui/ | wc -l   # 期望 0
   ```

6. **屏幕文件里不出现字面量颜色。** 颜色只能来自 `Frame::theme`。

   ```sh
   grep -rn "SDL_Color{" src/app/menu/ src/app/game/ src/app/overlay/ src/app/ui/ | wc -l  # 期望 0
   ```

7. **`SDL_RenderPresent` 全程序只有一处**：`src/app/environment.cpp`。屏幕不自己 present。

   ```sh
   grep -rn "SDL_RenderPresent" src/ | grep -v environment.cpp    # 期望空
   ```

8. **形状只能经 `Paint` 的 `append_*` 批处理。** 屏幕不直接构造 `SDL_Vertex`。
   `Paint` 是 `SDL_Renderer` 的唯一入口。

9. **画面不参与判定；位置只用 `state.song_now`。** 音符的深度是
   `(note.time - song_now) * 速度`，不碰 `host_now_ns`。不要改 `ViewState` 指向的对象
   （全是 const 指针）。

10. **单文件不超过 400 行。** `menu.cpp` 现在 1253 行、`view.cpp` 731 行、
    `desk_view.cpp` 945 行，都必须拆。

11. **只 `git add` 自己动过的文件。** 禁止 `git add -A`、禁止 `git add .`。
    提交前看 `git diff --cached` 确认里面只有自己的东西。提交信息写清楚改了什么和为什么。
    **不要替别的会话提交或合并它们的分支。**

12. **不新增任何第三方资产**（字体、贴图、图标、音效一律不许加进仓库）。
    仓库现有资产（`assets/y2k/`、Noto 图集）只许用。

13. **不要把派生状态搬回渲染对象的成员里。** 见第八节第 1 条。

14. **打歌画面的双拇指适配地基不许动**：左右各两轨的布局、滑动换轨、判定带、
    `make_playfield()` 和 `src/platform/**`。重画的是**长相**，不是**手感**。
    详见阶段 3 的「不许动」清单。

---

## 四、目录与职责

新的代码**放进新目录**，老文件删掉。不要做「先把文件挪一遍再改内容」这种事。

```
src/app/
  theme.hpp / theme.cpp        阶段 2 换成第 2.2 节的色板
  paint.hpp / paint.cpp        加 append_polygon / append_line；
                               阶段 2 删 gradient，阶段 3 删 append_rounded*
  font.hpp / font.cpp          阶段 0 加 spacing 参数（默认 0）
  resources.hpp / .cpp         阶段 2 删 dither() 和 scanlines()
  environment.hpp / .cpp       留（屏幕栈、present 唯一出口）
  screen.hpp                   Screen 接口；见第五节
  font_atlas_data.hpp          不动

  ui/                          新建（阶段 2）。外观层：只认 Theme 和 Paint，不认任何业务
    shapes.hpp / .cpp          实心多边形、斜切块、三角、细线
    widgets.hpp / .cpp         菜单项、按钮、滑块、复选框、单选框、进度条、列表行
    fracture.hpp / .cpp        卡片碎裂（固定种子）

  menu/                        新建（阶段 2）。启动菜单，**四层**
    menu.hpp / .cpp            对外接口（见第五节）+ 主菜单本体
    state.hpp / .cpp           状态机：当前页、当前项、hover/press/focus、翻页
    layout.hpp / .cpp          布局表：每一页每一控件的位置和命中区域
    draw.hpp / .cpp            绘制：把状态 + 布局 + ui/ 控件画出来
    pages.hpp / .cpp           选项页、软盘库页、改键台页、下载页的具体内容

  game/                        新建（阶段 3）。打歌画面
    view.hpp / .cpp            游戏画面（从现在的 view.* 搬过来重写）

  overlay/                     新建（阶段 2）。暂停 / 结算浮窗
    overlay.hpp / .cpp

  # 删除
  src/app/retro3d.*            阶段 1
  src/app/desk_view.*          阶段 1
  src/app/skeuo.*              阶段 2（等新控件层顶上之后再删，见第六节）
  src/app/view.*               阶段 3（挪进 game/ 后删）
  src/app/menu.*               阶段 2（挪进 menu/ 后删）
  src/app/overlay.*            阶段 2（挪进 overlay/ 后删）
```

`src/app/library.*`（扫目录找 `.osz` / `.wav`）、`src/app/config.*`、`src/app/chart_source.*`、
`src/app/package_source.*`、`src/app/audio_assets.*`、`src/app/main.cpp`、`src/app/app.*`
—— 这些**不是画面**，留在原地，只在需要时小改。

**`ViewState` / `ViewSettings` 跟着 `view.hpp` 一起搬进 `src/app/game/view.hpp`** ——
`view.hpp` 一删，它们的家就没了，而 `app.cpp` 天天用。`app.cpp` 的 include 跟着改，
这是 `app.cpp` 在这一轮**必须**动的地方之一（第五节说它改动不超过 100 行，这条算在里面）。

**`src/app/app.cpp` 是组装层**：它负责把菜单的意图（`load_requested_`、`keymap_changed_`…）
变成动作。画面重整**不应该**让它变动超过 100 行；它需要跟着改的只有：
菜单/浮窗的初始化调用（路径变了）、阶段 1 删 3D 桌面相关的代码。

---

## 五、必须保持不变的接口

`src/app/app.cpp` 现在按这些接口驱动菜单和画面。**保持这些签名和语义不变**，
`app.cpp` 就几乎不用改。列出来是为了让你知道边界在哪。

### `Menu`（对外）

```cpp
void init(const Theme&, Resources&, Paint&, int width, int height,
          Config* config, const std::string& config_path);

bool handle_event(const platform::InputEvent&) override;   // Screen
void draw(Frame&) override;                                  // Screen

bool quit_requested() const;
bool load_requested() const;   void clear_load_requested();
bool chime_requested() const;  void clear_chime_requested();
bool cancel_requested() const; void clear_cancel_requested();
bool settings_changed() const;  void clear_settings_changed();
bool keymap_changed() const;
void accept_keymap();  void refuse_keymap(const std::string& reason);
const platform::Keymap& keymap() const;
const Disk* selected_disk() const;
void refresh_disks();
void show_download(const std::string& name, bool generating);
void set_download_progress(double fraction, const std::string& stage);
void show_download_error(const std::string& message);
void close_download();
void set_app_focused(bool focused);
```

语义不变的几条：

- 菜单**不认识游戏**。它只报意图（「玩家进了屏幕」「键位改了」「选项变了」），由 `App` 决定
  做什么。菜单**不许**直接启动歌曲、直接改 `Session`。
- 改设置**直接写配置文件**（`Config` + `config_path`），和现在一样。
- 键位改动要走 `keymap_changed()` → `accept_keymap()` / `refuse_keymap()`，
  **不要**自己往文件里写键位。平台不认识的键名会走 `refuse_keymap`，这正是它存在的理由。

### `View`（`src/app/game/view.hpp`）

```cpp
void set_state(const ViewState* state);   // 唯一的数据入口
void set_lane_labels(std::vector<std::string>);
void set_settings(const ViewSettings&);
void start_countdown(std::int64_t end_ns);
void stop_countdown();
```

`ViewState` 和 `ViewSettings` 一起挪进 `src/app/game/view.hpp`
（`src/app/view.hpp` 阶段 3 删掉）。**字段和语义都不许改。**
它是画面和游戏逻辑之间唯一的接口。`lane_down[]` 只用于显示。

**「正在生成谱面」那类窗口**：`App::GameState` 枚举（`Menu` / `Loading` / `Countdown` /
`Playing` / `Paused` / `Results`）**保持现状**，它是游戏状态，不是屏幕栈。

### `Screen`（`src/app/screen.hpp`）

```cpp
virtual void draw(Frame&) = 0;
virtual void update(std::int64_t now_ns) {}       // 现在没人用；阶段 4 删
virtual bool handle_event(const platform::InputEvent&) { return false; }
virtual bool modal() const { return false; }       // 现在没人用；阶段 4 删
```

- 可以给 `Screen` 加 `on_enter()` / `on_exit()`，但**不要**大改这个接口。
- 下载窗口**不是**模态 `Screen`：它现在就是 `Menu` 内部画的，可以继续这么做，
  但要按新风格画（整页，不是 Win98 窗）。

---

## 六、阶段

**每阶段做完，跑该阶段的验收命令，然后停下来报告。** 报告里必须有：
改动的文件清单、验收命令的**实际输出**、一张截图
（用仓库里的离屏截图工具 `harker_shot`：**不开窗口、不需要 X 显示、不往用户桌面上弹东西**：

```sh
cmake --build build --target harker_shot
mkdir -p build/shot/out
SDL_VIDEODRIVER=offscreen ./build/harker_shot build/shot/out
```

它出 21 张：打歌画面的十种状态（空的、进键的、刚判掉的、褪色的、按住的、提前松手的、
开发者信息、中文、倒计时）加菜单的每一页。图里就是程序真正画的东西。
**不要用 X11 抓屏**（要 X 显示、要 ffmpeg，还会把窗口弹到用户桌面上）。）、
以及任何你觉得需要人来拍板的地方。**没有截图的界面改动不算做完。**

**每一阶段动手之前，先跑一遍 `harker_shot` 把改之前的图存下来**；改完再跑一遍对比。
这是最便宜的验收。

**删除的时机**：`Paint::gradient` 现在只被 `skeuo.cpp` 用，`append_rounded` 现在只被
`view.cpp` 用。这两个函数的删除分别放在**它们最后一个使用者被删掉的那个阶段**
（阶段 2 删 gradient，阶段 3 删 append_rounded）。**不要提前删**，会当场编译失败。

### 阶段 0：地基（不碰任何屏幕）

`src/app/note_states.cpp` 的纯函数化和 `harker_app_tests` **已经做完了**（提交 `f60606f`），
不要重做。这一阶段做剩下的五件事：

1. **先修 `Font::measure` 对 CJK 的双倍缩放**（`src/app/font.cpp`）。
   CJK 分支现在加的是 `cjk_->advance * scale * cjk_scale_`，而函数结尾**又乘了一次**
   `scale` —— 所以 `scale != 1` 时，`measure` 给汉字的宽度正好是**实际绘制宽度**的 `scale`
   倍。绘制那一边（`unit = scale * cjk_scale_`、`w = advance * unit`）只乘一次，是对的。
   **改法**：CJK 分支改成加**未缩放**的 advance，把 scale 统一留在结尾。
   **这一步必须在加字距之前**：菜单用 `kMainScale = 2.0f`，`Menu::bar_text`（`menu.cpp:829`）
   拿 `measure` 居中，所以**现在中文菜单项在选中条里向左偏了半行宽度**；
   `menu.cpp:1044` 右对齐的计数、`menu.cpp:1217` 截断下载信息，同样错。
2. **Theme 拆「颜色 / 几何」**：颜色和几何尺寸现在是混在 `Theme` 里的。拆成两组结构
   （`Theme::Color` 和 `Theme::Layout`）。**注意 `Theme::Metrics` 这个名字已经存在**
   （`theme.hpp:163`），照抄会撞名。
   **这一步是纯搬移，不许改任何一个数值。**
3. `Font::draw` / `Font::measure` 加 `float spacing = 0.0f`（默认 0）。字距按该字体的
   advance 加，不按固定像素。
4. **把形状的数学抽成不依赖 SDL 的头**：新建 `src/app/geometry.hpp`，只用自己定义的
   `struct Vec2`，放多边形、斜线、斜切块的形状数学；`paint.hpp` 的
   `append_polygon` / `append_line` 负责把 `Vec2` 转成 `SDL_Vertex`。
   **为什么**：`harker_app_tests` 只链 `harker_core`（**不链 SDL 是有意的** —— README 里
   那个 core-only 构建要在没 SDL 的机器上也能跑），而 `append_*` 的入参是
   `std::vector<SDL_Vertex>&`，要测它们就得把 SDL 引进测试目标。形状数学抽出来，
   测试才留得住。
5. **把字宽计算也抽成不依赖 SDL 的头**：新建 `src/app/font_metrics.hpp`，只吃
   `font_atlas_data.hpp` 里的 `AtlasMetrics` / `CjkAtlas`（都是纯数据），算出每个码点的
   前进宽度和一行文字的总宽；`Font::measure` 调它。
   **为什么**：和第 4 条同一个理由 —— `Font` 的头文件 include 了 SDL，app 层的测试目标
   链不上 SDL，字宽就测不了。抽出来之后，「汉字在 scale=2 下的宽度是绘制宽度的两倍」
   这条断言才留得住。

验收：

```sh
grep -n "spacing" src/app/font.hpp | wc -l                        # 期望 ≥ 1
ls src/app/geometry.hpp src/app/font_metrics.hpp                    # 两个都要在
git diff --stat f60606f..HEAD -- src/core/ src/platform/             # 必须为空
cmake --build build && ctest --test-dir build && ctest --test-dir build-core
```

`tests/app_tests.cpp` 要补的断言：

- 多边形的顶点顺序（顺时针/逆时针统一）、斜线的两个端点、斜切块的四个角；
- `measure("字", 2.0)` **恰好等于**该字在 scale=1 时绘制宽度的两倍（守住第 1 步）；
- 加了 `spacing` 之后，`measure("A B", 2.0)` 比 `measure("AB", 2.0)` 多出恰好一个间距。

报告：一张用新原语画的小图（一个斜切块 + 一条斜线 + 一段带字距的字）。

### 阶段 1：砍掉 3D 桌面

做：

1. 删 `src/app/retro3d.*` 和 `src/app/desk_view.*`，从 `CMakeLists.txt` 的源文件清单里删掉。
2. 菜单从「3D 电脑里的显示器」变成**顶层的平面界面**：菜单直接占满 1280×720。
   **这一阶段菜单仍然用 `skeuo` 的 Win98 画法**——它是临时的，但必须是**一个能用的菜单**，
   不是白屏。原来的四个镜头（屏幕 / 电脑 / 键盘 / 软盘架）在这个阶段**先全部铺平**
   （都变成菜单里的一页），软盘库和改键台先按现有逻辑搬成平面页，画法可以先凑合。
3. 改键台**必须**重建（原来在 3D 键盘上）：四列实心方块键帽。
4. 软盘库**必须**重建（原来在 3D 软盘架上）：一列大块 + 翻页条 + 删除（两击确认）。
5. `App` 里删掉 3D 桌面相关的代码（相机、`DeskView` 的初始化、屏幕贴图的来回搬运）。

**这一步不能先删 `skeuo`** —— 菜单现在靠它画 Win98 窗框，先删就没东西可画。

验收：

```sh
ls src/app/retro3d.cpp src/app/desk_view.cpp 2>&1 | grep -c "No such"   # 期望 2
grep -rn "retro3d\|desk_view" src/ CMakeLists.txt | wc -l                # 期望 0
cmake --build build && ctest --test-dir build && ctest --test-dir build-core
./build/harker --headless --autoplay --backend null
```

报告：菜单主页面、软盘库页、改键台页各一张截图；改键台改一个键后 `harker.conf` 里键位
确实变了（贴出 diff）。

### 阶段 2：菜单重写（四层）+ Monogatari 外观层

做：

1. **新建 `src/app/ui/`**：`shapes` / `widgets` / `fracture`。
   - `widgets` 里每个控件：**绘制和命中检测用同一组几何数**。
   - 控件不许知道自己在哪个页面。
   - `fracture`：固定种子，260ms，线性，碎片一次 `geometry` 提交。
     碎的是**那一项的朱红块**；块上的白字在碎裂开始的那一帧**直接消失**（硬切，
     **不淡出** —— 见 2.5）。不要为了把字也切成碎片而去渲染文字贴图，太贵。
2. **新建 `src/app/menu/`**，按第五节的四层拆：`state`（状态机）/ `layout`（布局表）/
   `draw`（绘制）/ `pages`（各页内容）。**用控件 + 布局表替掉现在那 26 个枚举值和
   `control_at()` 里的 26 个 `if`**。
3. **把 `Menu` 和 `Overlay` 各自那套 hover/press/focus 输入状态机合成一套**
   （现在两份是各写一遍的，几乎逐字重复），放到 `ui/` 里。
4. **菜单的信息架构照现在的来**：`LIBRARY` 页里选中的盘，就是 `PLAY` 时用的盘
   （现在就是 `activate(kPlay)` 看 `desk_.selected_disk()` 这么做的）。
   **`PLAY` 时一个盘都没选** → 弹一个「驱动器是空的」提示块（现在叫 `drive_empty_note_`），
   **不要**自己发明别的行为。
5. `theme.hpp` 换成第 2.2 节的色板。**保留** `Theme::Game` 里和轨道几何有关的**尺寸**
   （`lane_width`、`lane_gap`、`field_top`、`judge_y`、`pixels_per_second`、`draw_ahead`…），
   这些是画和输入共用的。只换**颜色**，尺寸不动。
6. 删 `src/app/skeuo.*`（新控件层顶上之后才删）、删 `Paint::gradient`（它最后一个使用者
   是 `skeuo.cpp`）、删 `Resources::dither()` 和 `Resources::scanlines()`。
7. **壁纸功能整体删掉**：`[ Background... ]` 选项、背景页、`Menu` 里壁papers 的代码、
   `Resources` 里的壁纸加载。物语风格没有桌面贴图。
8. `src/app/overlay/` 新建，暂停 / 结算浮窗按第 2.8 节重画。
9. `CMakeLists.txt` 同步。

验收：

```sh
grep -rn "skeuo\|gradient" src/ CMakeLists.txt | wc -l     # 期望 0
grep -rn "dither\|scanlines" src/app/resources.hpp src/app/resources.cpp | wc -l   # 期望 0
grep -rn "SDL_Render\|SDL_Color{" src/app/menu/ src/app/ui/ src/app/overlay/ | wc -l  # 期望 0
wc -l src/app/menu/*.cpp src/app/menu/*.hpp src/app/ui/*.cpp src/app/ui/*.hpp   # 每个 ≤ 400
cmake --build build && ctest --test-dir build && ctest --test-dir build-core
./build/harker --headless --autoplay --backend null
```

报告：五个页面各一张截图；碎裂动画的**连续三帧**截图；浮窗两张截图。

### 阶段 3：打歌画面重画

做：`src/app/game/view.{hpp,cpp}`，按第 2.8 节的打歌画面速查**和 2.9 的打击感**重画。

**不许动 —— 这是双拇指 4K 铺面的适配地基，重画时一个都不能碰**：

- `make_playfield()` 和 `src/platform/**` 一行不改；
- 四条轨道**左右各两轨、中间留缝**的布局（`lane_width` 176 / `lane_gap` 88 /
  `field_top` 104 / `judge_y` 576）；
- **滑动换轨**（手指滑过轨界 10 像素才换轨，同一时间戳先抬旧轨再按新轨）；
- **判定带**（判定线以下那块底色，拇指停的地方）；
- 音符的深度 = `(note.time - song_now) * 速度`，不碰 `host_now_ns`。

要改的：

- 音符改成实心直角条，删掉圆角长条、判定框、扩散的圈、CRT 扫描线、网点玻璃、
  透视路面、浮空面板；
- 顶部 HUD 一行 + 进度条 + 大号连击 + 判定字；
- 漏击的音符继续往下掉并变 `note_missed`；
- **打击感**：2.9 的 ①–④ 全部做（命中即碎、冲击帧的实心色块、判定带闪 120ms、
  连击数字被敲一拳）。⑤ 边缘闪可选，做的话要按 60ms 节流；
- `view.cpp` 是 `append_rounded` 最后一个使用者，所以**这一阶段删掉**
  `Paint::append_rounded` 和 `append_rounded_frame`；
- **这一版不要用 `Paint::clip`**：它是 renderer 的全局状态，没有栈、没有作用域，
  调用方必须手工配对还原，拆 `view.cpp` 时最容易漏。阶段 4 再连同 `Paint::clip` 一起删；
- **不要**把音符状态的派生逻辑搬回 `View` 的成员（见第八节第 1 条）。

验收：

```sh
grep -rn "SDL_Render\|SDL_Color{" src/app/game/ | wc -l    # 期望 0
grep -rn "append_rounded" src/app/ | wc -l                  # 期望 0
cmake --build build && ctest --test-dir build && ctest --test-dir build-core
./build/harker --headless --autoplay --backend null
```

**判定数必须和基线一模一样。** 基线值（`rewrite/presentation-layer` 的 `f60606f`，
`./build/harker --headless --autoplay --backend null` 的输出）：

```
judged   59 / 59
perfect  59   great 0   good 0   miss 0
score    1000000   max combo 59
```

报告里把这四个数和阶段 2 结束时的数**并排**贴出来。

报告：三张截图（打歌中、命中瞬间、结算）+ 碎裂动画的连续三帧。

### 阶段 4：清理 + 文档

做：

1. **修「一帧取两次时钟」**：`Environment::update()` 和 `Environment::draw()` 现在各取一次
   `host_now_ns()`。一帧里的时间应该只有**一个**来源，两次取可能落在不同的微秒上。
   改成一次取、两个地方用。
2. 删死代码：`Screen::modal()`（`Overlay` 覆盖了它，但**没有任何地方调用**）、
   `Environment::has_modal()`（零引用）。
   `Paint::clip` **不是死代码**（阶段 3 之前的 `view.cpp:153` 和 `:244` 在用）——
   阶段 3 已经不用它了，**这一阶段连同 `Paint::clip` 一起删**。
3. `Paint` 的自由函数（`append_rect` / `append_fade` / `append_rounded*` 这些命名空间里的
   自由函数）收成类成员，别再散在命名空间里。
4. 更新 `CLAUDE.md` 的分层图（`view/` → `game/`，加 `ui/`，去掉 `retro3d/`）和
   「当前状态」一节。
5. 更新 `docs/presentation-api.md`：色板、目录、`ui/` 层、`Font` 的 spacing 参数、
   `Theme` 的颜色/几何拆分。**把已经过时的段落改掉**，不要只往里加。
   （现在这份文档已经和代码对不上了：它漏了 `ViewSettings`，还说
   「`env.update()` 把时钟给屏幕」，而实际上没有任何屏幕覆盖 `Screen::update`。）

验收：

```sh
grep -rn "SDL_Render\|SDL_Color{" src/app/ | grep -v "paint.cpp\|font.cpp\|environment.cpp\|resources.cpp" | wc -l  # 期望 0
grep -rn "SDL_RenderPresent" src/ | grep -v environment.cpp    # 期望空
grep -rn "has_modal\|Paint::clip\|modal()" src/app/ | wc -l     # 期望 0
cmake --build build && ctest --test-dir build && ctest --test-dir build-core
./build/harker --headless --autoplay --backend null
```

报告：两张浮窗截图 + 更新过的文档段落。

---

## 七、不做什么

- 不碰 `src/core/**`，不碰 `src/platform/**`。
- 不改判定语义、不改判定窗口。
- 不做换肤界面（`Theme` 仍是编译期的数据；这一轮不造第二套配色）。
- 不加新字体、新贴图、新音效、新图标。
- 不做竖屏布局、不做刘海/圆角/手势条的安全区。
- 不做触屏专用的时间戳修正。
- 不做壁纸功能（删掉，见阶段 2）。
- 不改 `harker.conf` 的格式。已有的键位、选项、列选择照旧能读。
- 不重构 `src/app/library.*`、`config.*`、`chart_source.*`、`package_source.*`、
  `audio_assets.*`。
- 不做「顺手优化」。看到别的问题**记下来，在报告里说**，不要动手。

---

## 八、已知的坑（上一轮排查出来的，别再踩）

1. **别把派生状态搬回渲染对象的成员里。** `View` 曾经用四个成员（`note_state_` /
   `tails_` / `miss_at_` / `results_seen_`）把判定结果做成一份**跨帧累积**的增量投影。
   这份投影是这个仓库里唯一一处「派生状态缓存在渲染对象里」的地方，也是那个
   「第一首歌打中的音符不消失、漏掉的也不变灰」的永久 bug 的来源（修过一次，修的是症状）。
   现在它是 `src/app/note_states.cpp` 的 `compute_note_states()`：**输入是谱面、判定列表和
   歌曲时间，输出是每个音符的状态；每帧从头扫一遍，什么都不跨帧保留，所以结果只取决于
   这三个输入，和调用次数无关。** 等价性用随机图表 + 随机判定流对比过旧算法，32000 帧零差异，
   测试在 `tests/app_tests.cpp` 里。
   **重构时最容易犯的错就是想当然地把这份纯函数又变回成员缓存。不许。**
2. **`Menu` 和 `Overlay` 各有一套 hover/press/focus 输入状态机和窗口绘制**，
   `menu.cpp` 里有五处近乎逐字重复的 `skeuo` 四连调用。阶段 2 要合成一套。
3. **`Menu` 有 26 个枚举值 + `control_at()` 里 26 个 `if`**，没有 widget 抽象。
   阶段 2 用控件 + 布局表替掉。
4. **`skeuo` 里那套 Win98 真控件（`draw_checkbox` / `draw_radio` / `draw_slider`）是
   整组死代码**——菜单用的是终端 ASCII 假控件，不是它们。删 `skeuo` 时一并删干净。
5. **一帧取两次时钟**：`Environment::update()` 和 `Environment::draw()` 各取一次
   `host_now_ns()`。阶段 4 修。
6. **死代码**：`Screen::modal()`（`Overlay` 覆盖了它，但**没有任何地方调用**）、
   `Environment::has_modal()`（零引用）。阶段 4 删。
   `Paint::clip` **不是死代码** —— 阶段 3 之前的 `view.cpp:153` 和 `:244` 现在在用。
   删它的真实理由是：它是 renderer 的**全局状态**，没有栈、没有作用域，调用方必须
   手工配对还原，拆 `view.cpp` 时最容易漏。阶段 3 不要用它，阶段 4 再删。
7. **性能数字别乱引**：真实显卡（opengles2）下打歌画面约 **7 ms/帧**、菜单 3D 10–16 ms。
   `d167913` 的提交信息里那个「软件渲染下菜单 85 ms/帧、游戏 49 ms/帧」是**没有 GPU 落到
   软件渲染**的情况，不是常态。别拿它当基线。

---

## 附：这份提示词自检清单

交活之前，逐条打勾：

- [ ] `git diff --stat f60606f..HEAD -- src/core/` 为空
- [ ] `git diff --stat f60606f..HEAD -- src/platform/` 为空
- [ ] `grep -rn "SDL_Render" src/app/menu src/app/game src/app/overlay src/app/ui` 为 0 行
- [ ] `grep -rn "SDL_Color{" src/app/menu src/app/game src/app/overlay src/app/ui` 为 0 行
- [ ] `grep -rn "SDL_RenderPresent" src/ | grep -v environment.cpp` 为空
- [ ] `src/app/retro3d.*`、`desk_view.*`、`skeuo.*` 已删除，仓库里没有残留引用
- [ ] `grep -rn "append_rounded\|gradient(" src/app/` 为 0 行
- [ ] `grep -rn "dither\|scanlines" src/app/resources.*` 为 0 行
- [ ] 每个源文件 ≤ 400 行
- [ ] `ctest --test-dir build` 和 `ctest --test-dir build-core` 全绿
- [ ] `src/app/geometry.hpp` 和 `src/app/font_metrics.hpp` 都在，且都不依赖 SDL
- [ ] `Font::measure` 对汉字不再双倍缩放（`measure("字", 2.0)` 恰为 scale=1 绘制宽度的两倍）
- [ ] `./build/harker --headless --autoplay --backend null` 跑完，
      判定数是 `judged 59 / 59, perfect 59, great 0, good 0, miss 0, score 1000000`
- [ ] 打击感 ①–④ 都在（命中即碎、冲击帧色块、判定带闪 120ms、连击数字被敲一拳）
- [ ] 派生状态没有回到渲染对象的成员里（`compute_note_states()` 还在被用）
- [ ] `git diff --cached` 里只有自己动过的文件
