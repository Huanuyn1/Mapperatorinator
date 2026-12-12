# 表现层 API 与个性化指南

这份文档写给之后改画面的人：表现层读哪些数据、现在画在哪里、想改某个效果该动哪个文件。
所有类型和函数名都对应仓库里现有的代码。本文核实于 **2026-12-12**（打歌画面改成蒸汽波之后）。

## 1. 表现层在哪里

表现层在 `src/app/`。下面一层是**环境**（谁在画、用什么画、什么配色），上面一层是**屏幕**（画什么）。

| 文件 | 职责 |
| --- | --- |
| `environment.hpp` `environment.cpp` | **环境**：renderer、画布尺寸、时钟、屏幕栈、主题、资源；统一 present |
| `theme.hpp` `theme.cpp` | **主题**：`Theme::Color`（所有颜色）和 `Theme::Layout`（所有尺寸） |
| `paint.hpp` `paint.cpp` | **画笔**：`Paint`。`SDL_Renderer` 的唯一入口 |
| `geometry.hpp` | 形状的数学：多边形三角化、斜线、斜切块、三角。**不依赖 SDL** |
| `font.hpp` `font.cpp` `font_metrics.hpp` `font_atlas_data.hpp` | 烘焙位图字体；`font_metrics.hpp` 是字宽，**不依赖 SDL** |
| `resources.hpp` `resources.cpp` | **资源**：六张字体图集 + 背景皮肤贴图（`assets/y2k/skin/background.png`） |
| `screen.hpp` | `Screen` 接口（画、收输入）和 `Frame`（画的时候拿到的东西） |
| `ui/shapes.*` `ui/widgets.*` `ui/fracture.*` `ui/term.*` | **外观层**：色块、输入状态、碎裂、字符网格。只认 Theme 和 Paint |
| `menu/menu.*` `menu/state.*` `menu/layout.*` `menu/pages.*` `menu/draw.*` | **启动菜单**，四层：状态机、布局表、各页内容、绘制 |
| `game/view.*` `game/road.hpp` | **打歌画面**；`road.hpp` 是路面的透视 |
| `game/spectrum.*` | **频谱**：从解码后的音乐算出低/中/高频、响度和 32 个窄频段的强度。不依赖 SDL，测得到 |
| `game/visualizer.*` | **可视化**：反馈缓冲，画在路的后面；只读 `Spectrum` 和主题 |
| `key_sound.*` | **按键音效**：按下就响的触发规则和混音（不看判定），只有长按收尾那一声读判定结果；音高和音量跟着频谱走（`game/melody.*`）；不参与判定。见 `docs/key-sounds.md` |
| `overlay/overlay.*` | **暂停 / 结算浮窗**（叠在打歌画面上） |
| `app.hpp` `app.cpp` | 程序外壳：配置、谱面、音频、歌曲、判定；把画面交给环境 |
| `menu_text.hpp` `overlay_text.hpp` `view_text.hpp` | 全部文案，英文和中文各一张表 |
| `note_states.*` | 判定结果到画面状态的纯函数 |
| `playfield_layout.hpp` `src/platform/playfield.hpp` | 轨道几何：画面和输入共用 |

不属于表现层、改画面时不用碰的：`src/core/`（谱面、判定、时钟、混音）和 `src/platform/`。

### 1.1 依赖方向

```
        App（外壳：歌曲、判定、音频）
          │  只填 ViewState、只调 screen/modal 的推入弹出
          ▼
     Environment（环境：renderer、时钟、屏幕栈、present）
          │  持有
          ├── Theme（颜色与尺寸）      ├── Resources（字体）
          ├── Paint（SDL_Renderer 的唯一入口）
          └── Screen 栈
                ├── Menu / View（底下的屏幕）
                └── Overlay（浮在上面的窗口）
```

### 1.2 规矩

1. **屏幕里不出现 `SDL_Render*`。** 要画东西就走 `Frame::paint`。
2. **屏幕里不出现字面量颜色。** 颜色一律来自 `Frame::theme`。
3. **屏幕不自己 present。** 只有 `Environment::present()` 呈现。
4. **形状只经 `Paint::append_*` 批处理。** 屏幕不直接构造 `SDL_Vertex`。

## 2. 一次改动落在哪里

| 想改什么 | 动哪里 | 不用动哪里 |
| --- | --- | --- |
| 换配色 | `theme.hpp` 的 `Theme::Color` | 任何屏幕 |
| 改菜单或打歌画面的尺寸 | `Theme::Layout`（轨道几何在 `Layout::Game`，画和输入共用） | `core/` |
| 加一种形状 | `geometry.hpp` + `Paint::append_*` | 任何屏幕 |
| 换字体 | `resources.cpp`，图集用 `tools/bake_font_atlas.py` 重新烘 | 任何屏幕 |
| 改控件的样子 | `ui/widgets.cpp` | 任何屏幕 |
| 改菜单某一页的文案、控件、动作 | `menu/pages.cpp`，位置在 `menu/layout.cpp` | 别的页 |
| 改打歌画面的反馈 | `game/view.cpp` | `core/`、`platform/` |

## 3. 每帧发生什么

有窗口时先跑启动菜单（`--headless` 和 `--skip-menu` 跳过）。菜单期间事件全部交给 `Menu::handle_event`，
一条也不进 `Session`；点了 Play、碎裂结束后才进游戏主循环。

`App::tick()` 按这个顺序走：

1. `host.poll(...)` 取出事件。落在轨道上的按下和抬起带着系统给的时间戳，换算成歌曲时间交给 `Session`；
   其余事件（指针移动、没绑定的键）不进 `Session`；Esc 暂停。
2. `env.update()`：取这一帧的时间。
3. 游戏状态下：`clock.update(audio->clock())`，`song_now = clock.now(host_now)`；脚本输入按时间喂进去；
   `session.advance(song_now)`；把 `Chart`、`Score`、判定结果、时钟状态填进 `ViewState`，交给 `View::set_state()`。
4. `env.draw()`：先画栈底的屏幕，再画浮在上面的窗口。菜单在这一步里完成碎裂（`menu::tick`）。
5. `env.present()`。

音频线程在另一条线上。画面只读第 3 步拿到的数据，不参与判定。

`App::GameState` 枚举（`Menu` / `Loading` / `Countdown` / `Playing` / `Paused` / `Results`）说的是**游戏状态**，
不是画面的栈；暂停时压入 `Overlay`，恢复时弹出。

## 4. `ViewState`：打歌画面每帧能读到的全部数据

定义在 `src/app/game/view.hpp`。

| 字段 | 类型 | 含义 |
| --- | --- | --- |
| `chart` | `const Chart*` | 谱面：标题、轨道数、音符列表 |
| `score` | `const Score*` | 当前分数、连击、各等级计数、平均偏差 |
| `results` | `const std::vector<Judgement>*` | 已做出的全部判定，按时间顺序 |
| `clock` | `const SongClock*` | 歌曲时钟；`clock->stats()` 有采样数和跳变次数 |
| `audio_name` `sample_rate` | `const char*` `int` | 音频后端名和设备采样率 |
| `song_now` `song_end` | `SongTime` | 当前歌曲时间和谱面结束时间，微秒 |
| `host_now_ns` | `std::int64_t` | 这一帧的单调时钟，纳秒 |
| `lane_down` | `std::array<bool, kGameLanes>` | 四条虚拟轨此刻是否按着，只用于显示 |
| `last_judgement_ns` `has_judgement` | | 最近一次判定的时刻，是否已经有过判定 |
| `music` `music_frames` | `const float*` `std::size_t` | 解码后的音乐(单声道,采样率同 `sample_rate`),没在播放时为空。路后面的画面按 `song_now` 读它;判定不读它 |

`ViewSettings`（同一文件）：`scroll_speed`、`show_fps`、`hide_notes`、`debug`、`language`、`quality`
（路后面的画面画多少：0 不画，1 轻量，2 全部）。
需要更多数据时在 `ViewState` 里加字段，并在 `app.cpp` 里填上。这是画面和游戏逻辑之间唯一的接口。

## 5. `Theme`：颜色和尺寸的唯一真源

`src/app/theme.hpp`。颜色在 `Theme::Color`，尺寸在 `Theme::Layout`，两组分开：换风格只动颜色，
画和输入共用的几何留在 `Layout::Game` 里不动。

| token | 值 | 用途 |
| --- | --- | --- |
| `term.background` | `#0a0e10` | 全屏底色 |
| `term.text` `term.bright` `term.dim` | `#2bd866` `#8affb4` `#1b743f` | 磷光绿：正文 / 高亮 / 暗处 |
| `term.cyan` `term.amber` `term.red` `term.white` | `#5ce1e6` `#ffb000` `#ff5555` `#e8f2ec` | 数值 / 警告、进度条 / 出错 / 强调 |
| `accent` `accent_2` | `#ffb454` `#46e8c0` | 选中项和当前按钮的色块：从琥珀渐变到薄荷绿 |
| `lane[0..3]` | `#46e8c0` `#5ca8ff` `#ffb454` `#ff5cd0` | 菜单改键台的键帽：薄荷 / 蓝 / 琥珀 / 品红 |

**打歌画面有自己的一套颜色**：`Theme::Color::Vapor`，只有 `game/` 读它，菜单不读。
它用的是终端的配色（深蓝黑、冷白、琥珀和薄荷、四轨的颜色），在上面画了一层蒸汽波的黄昏：
地面（`floor_far` `floor_near`；路的远端在屏幕顶端，所以通常没有天空可看，`sky_*` 是路变短时才用的）、
条纹太阳（`sun_top` `sun_mid` `sun_low`：琥珀到品红；`halo` 是它周围的光晕）、
地面网格（`grid_across` `grid_along`）、玻璃路面和两条边（`glass`；`rail_left` 薄荷、`rail_right` 琥珀）、
四轨（`lane`：薄荷 / 蓝 / 琥珀 / 品红）、四种判定（`grade_*`：白 / 灰紫 / 暗紫 / 朱红）、
文字（`text` `dim` `dead`），以及可视化的墨水（`ink`：从低频到高频是琥珀 / 薄荷 / 蓝）。

`Theme::Layout::Game` 是打歌画面的尺寸：`lane_width` 176、`lane_gap` 88、`field_top` 0（路的远端，在屏幕顶端，路因此占满全屏）、
`judge_y` 624、`far_scale` 0.5（远端是判定线处宽度的多少）、`sun_y` `sun_radius`（太阳的位置和大小）、
`rays_y`（可视化的射线从路的哪一截开始）、`floor_line_seconds`（地面横线的间隔）、`pixels_per_second`、`draw_ahead`、
`note_height` 52、`note_inset` 6、`hold_inset`。
`Theme::Layout::Menu` 是菜单和浮窗的尺寸。颜色和尺寸都是普通数据，不是常量。

## 6. `Paint` 和形状

`Paint` 的原语：`clear`、`fill`、`frame`、`texture`（两张）、`geometry`（带顶点色的多边形；
两个重载：纯色的，和从贴图上切下来、由顶点色上色的）、`debug_text`。
另有 `draw_calls()` / `reset_draw_calls()`：这一帧给了渲染器多少次调用。

混合模式也只在 `Paint` 里设：`set_blend`（不带贴图的图形）和 `set_texture_blend`（带贴图的，模式挂在贴图上），
各有 `Alpha`（盖上去）、`Add`（光，只能变亮）、`Multiply`（把已有的画面按画上去的颜色压暗）三种。
`target_size()` 给出当前渲染目标在绘制坐标里的大小：往一张小贴图里画时要先问它，
因为渲染器对渲染目标是否套用逻辑缩放是它自己的事。

批处理的形状是 `Paint` 的静态成员，往 `std::vector<SDL_Vertex>&` 里加，最后一次 `geometry` 提交：

- `append_rect` 实心矩形；
- `append_fade` 上沿到下沿变色。**只用在两处**：碎裂碎片的消失、命中闪光往回退；
- `append_polygon` 凸多边形（角点顺时针或逆时针都行，出来的三角形统一顺时针）；
- `append_line` 一条线：1px 细线、斜线。

坐标是程序的逻辑像素（画布 1280×720），窗口系统负责缩放。形状的数学在 `geometry.hpp`（`Vec2`、
`signed_area`、`convex_triangles`、`line_quad`、`cut_block`、`triangle_right`），不依赖 SDL，
所以 `tests/app_tests.cpp` 测得到它。

## 7. 字

`Resources` 有六张脸：`mono()`（等宽 11 像素）、`bold()`、`regular()`（MS Sans Serif）、
`hud()`（Noto 22，平滑）、`judge()`（Noto 48）、`combo()`（Noto 96）。

`Font::draw` 和 `Font::measure` 收 `float spacing = 0.0f`：字距按每个字形自己的 advance 加
（等宽图集和 Noto 的 advance 不一样），末字之后不加，不增加绘制调用。菜单项用 0.35em
（`ui::kItemSpacing`），标题用 0.3em（`ui::kTitleSpacing`），正文用 0。
另有一个重载多收两个参数:下沿的颜色(上沿到下沿渐变)和倾斜量(0.2 是五分之一坡度,脚不动、头往右)。
打歌画面的分数、连击和判定字用它;没有图集、退回 SDL 点阵字体时不渐变也不倾斜。

字宽在 `font_metrics.hpp`：`glyph()` 决定一个码点用哪张图集、advance 是多少，`line_width()` 算一行；
`Font::measure` 和 `Font::draw` 都调它，所以量出来的宽度和画出来的宽度不会走样。

字体不用引 SDL3_ttf：`tools/bake_font_atlas.py` 把字体离线烘成码点图集和字宽表
（`src/app/font_atlas_data.hpp`）。**改了中文文案要重跑它**，把 PNG 和头文件一起提交。
图集之外的字符不显示，也不报错。缺图集时 `Font` 自动退回 SDL 的 8×8 点阵字体。

## 8. `ui/`：外观层

- `shapes`：`rect`、`rule`、`cut_block`、`marker`、`back_marker`。都往批处理里加。
- `widgets`：`contains`、`control_at`、`Input`（`hover` / `pressed` / `focus`，`moved` / `down` / `up` /
  `step`；菜单和浮窗共用这一套输入状态）。
- `fracture`：`fracture()` 把一块切成 4–8 个凸多边形。第一刀的两侧是两种颜色，沿刀口反向错开，
  然后各自匀速向外飞、线性缩小到 0；刀光在头三分之一的时间里划过画面。固定种子，每次形状一样。
  菜单的选中块用 260 毫秒（`Fracture::kMenuDurationNs`），打歌的命中音符用 75 毫秒。
  `Fracture` 类是「从某一刻开始、持续一段时间」的包装；打歌画面用的是无状态的 `fracture()`，每帧现算。
- `term`：`Term` —— 文字和图形的网格。`put` / `centre` 放一行字；`gradient` / `block` /
  `outline` / `rule` / `track` / `panel` / `box` 画色块、边框、粗线、滑块轨道、面板、复选框。
  **结构用图形画**（线 2–4 像素、带柔边），文字用等宽字体。`draw_backdrop` 画背景的细网格和两团柔光。

## 9. `menu/`：启动菜单

五页，每页占满画面：主菜单、选项、软盘库、改键台、载入页。另有盖在页面上的提示块。
每一页都是 91 列 25 行的字符网格（等宽字体放大两倍，14×28 一格），控件的矩形和它的文字落在
同一格上。选中项背后是朱红色块，确认时色块碎裂。

| 文件 | 内容 |
| --- | --- |
| `menu.hpp` `menu.cpp` | 对外接口（`Menu`）和输入路由 |
| `state.hpp` `state.cpp` | 状态机：当前页、选中项、选项、软盘、改键、载入、提示块；按键处理；存配置 |
| `layout.hpp` `layout.cpp` | 布局表：`build_layout()` 给当前页每个控件一个矩形，顺序就是键盘走的顺序 |
| `pages.hpp` `pages.cpp` | 各页内容：控件清单、文案、激活后的动作 |
| `draw.hpp` `draw.cpp` | 绘制：状态 + 布局 + `ui/` 控件 |

`Menu` 的对外接口（`app.cpp` 按这些驱动）：`init`、`handle_event`、`draw`、`quit_requested`、
`selected_disk`、`refresh_disks`、`load_requested`、`chime_requested`、`cancel_requested`、
`settings_changed`、`keymap_changed` / `keymap` / `accept_keymap` / `refuse_keymap`、
`show_download` / `set_download_progress` / `show_download_error` / `close_download`、`set_app_focused`。

语义：菜单**不认识游戏**，只报意图，由 `App` 决定做什么。改设置直接写配置文件。键位改动走
`keymap_changed()` → `accept_keymap()` / `refuse_keymap()`，平台不认识的键名不会进文件。

交互：方向键移动、Enter / 空格确认、Esc 返回（主菜单上 Esc 退出）、数字键 1–4 在主菜单直接选；
指针按下和抬起落在同一个控件上才算一次点击，滑块按住拖动。确认主菜单的一项时，那一块**碎裂**
（260 毫秒，期间输入锁定），碎完才换页或开始载入；没选软盘就按 PLAY 弹「驱动器是空的」。
删除软盘要按两次，第一次把按钮变成「再点一次删除」，几秒后自动还原。

## 10. `game/`：打歌画面

`view.hpp` 里有 `ViewState`、`ViewSettings` 和 `View`（`set_state` / `set_settings` /
`start_countdown` / `stop_countdown` / `draw`）。`view.cpp` 画一屏的全部内容。

2026-12-12 起打歌画面是**蒸汽波风格**，设计稿和对照表在 `docs/design/vaporwave-2026-12-11/`。
从后到前：地面 → 可视化（`visualizer.*`）→ 太阳和光晕 → 地面网格 → 暗角 → 玻璃路面、
横档、轨道边线、左薄荷右琥珀的边 → 按键光柱 → 音符 → 判定线和接键框 → 命中反馈 → HUD → 扫描线。

- **路**：从屏幕顶端一直到判定线，占满全屏；判定线以上按透视收窄到一半宽（`far_scale`），以下仍是输入用的平面列，
  宽窄和位置没变。玻璃远端更透、近端更暗，连两条轨中间的缝隙也铺上。横档每 0.25 秒一道、近粗远细。
- **太阳**：条纹太阳在路的远端后面，被玻璃压暗；光晕跟着低频呼吸。
- **音符**：烘焙好的图集，一轨一列、上下两排，每格 256×84。上排是音符面：**实心的一块**，
  方角，边缘一圈亮边。颜色是**画面自己的蒸汽波色调**：条纹太阳那三个颜色
  （`sun_top` 琥珀 → `sun_mid` 玫瑰 → `sun_low` 品红）从上到下铺在音符上——
  一个音符就是它落下来时经过的那片天空。**四条轨道一样**：四种高饱和色同时出现，
  眼睛读出来的是「土」；轨道靠位置分，不靠颜色分。
  跟音符有关的东西（接键框、轨道光柱、命中特效）用 `sun_low` 的品红。
  下排是**环状的辉光**：紧贴着音符的边亮一圈，外面一圈更宽更淡的晕，中间是空的。
  音符是光，不是东西，所以**没有投影**。
  音符**躺在路上**：远边比近边窄，两边都朝灭点倾，和轨道一起收。
  做法是 `depth_at_y()` 把屏幕上的 y 换回深度（`road.scale_at` 的反函数，注意屏幕的
  y 往下增大，判定线**以上**才是远处），再用 `x_at` / `scale_at` 换出两边的位置和宽度。
  高 64 像素（`note_height`）。
  长按是半透明柱加一条亮芯，头上一条亮边。漏击的音符变灰，按原速继续落：过线后不再减速。
- **判定跟着画面一起变大**：判定线的粗细（`kLineHalfRatio`）和它那圈光的高度
  （`kLineGlowRatio`）、接键框上下够到多远（`kKeyAboveRatio` / `kKeyBelowRatio`），
  都是音符高度的比例——音符加高，判定线、接键框一起跟着长。
- **按键**：每轨一块贴在路面上的区域，判定线以上跟着透视收窄，以下是平的。静止时是淡淡的发光，判定线上有一道亮线；
  按下时整块发亮；判定成功时整块变成实心，保持 140 毫秒，再用 140 毫秒退回去。
- **HUD**：左上分数、准确率、时间和四种判定计数；右上曲名；路中央连击和判定字（色散：薄荷、琥珀、白三层）；
  顶部 3 像素进度条（琥珀到薄荷）。字用 `hud()` / `judge()` / `combo()` 三张脸，标签用 `mono()`。
- **可视化**：`Spectrum` 每帧从 `state.music` 的 `song_now` 处取 2048 个采样做 FFT，得到低/中/高频、响度和
  32 个窄频段的强度（都是快升慢降）。`Visualizer` 把每个频段画成路两侧的一根射线：低频在水平方向、高频朝下，
  长度就是该频段的强度（弱的频段会抬一点），直接画在画布上；同一份墨水以很淡的浓度加进反馈缓冲
  （上一帧贴在一张网格上往外取样、整体转一点，再叠颗粒，颗粒同时承担衰减，固定每秒 60 次），留下短短的拖尾。
  缓冲很小（320×180 或 480×270），放大后铺满画布。档位由 `ViewSettings::quality` 决定，帧率跟不上时自动降档且不再升回。

打击感（都在 `view.cpp`，都以**判定时刻** `note.time + delta` 为起点）：

| 反馈 | 时长 | 做法 |
| --- | --- | --- |
| 音符消散 | 120 毫秒 | 命中的音符不直接消失：放大、变淡 |
| 爆光 | 130 毫秒 | 按键上一团柔光，先白后变成本轨颜色 |
| 按键实心 | 140 + 140 毫秒 | 判定成功时整块变成实心，保持 140 毫秒再淡回；按着时整块发亮 |
| 光环 | 220 / 340 毫秒 | 两圈，一快一慢，接键框向外放大、变淡 |
| 火花 | 380 毫秒 | 每个命中十四颗，沿各自轨迹画成短线，方向由音符序号定死，每帧现算 |
| 轨道光柱 | 220 毫秒 | 从判定线往上的色柱；按键按着时也亮 |
| 连击被敲 | 80 毫秒 | 连击数字变大一点 |
| 判定字 | 450 毫秒 | 出现时略大，最后 150 毫秒淡出；偏差早薄荷晚琥珀 |

音符状态的派生在 `note_states.cpp` 的 `compute_note_states()`：输入是谱面、判定列表和歌曲时间，
每帧从头扫一遍，**什么都不跨帧保留**。不要把它改回 `View` 的成员缓存——那正是「第一首歌打中的
音符不消失」那个 bug 的来源。漏击的判定没有自己的时刻，画面按音符时间 + 200 毫秒（判定的
good 窗口加宽限）推算。

## 11. `overlay/`：暂停 / 结算浮窗

`Overlay` 是一个叠在打歌画面上的 `Screen`：一个带 2 像素边框的面板，后面的画面被半透明的底色盖住，按钮竖排，
键盘所在的按钮是朱红色块。`set_title` / `set_lines` / `set_buttons` 摆内容，`pressed_button()`
报按了第几个，由程序决定那个按钮是什么意思。

## 12. 改表现层时不要动的东西

- **不要在画面里做判定。** 判定只在 `Session::advance` 里发生。
- **位置只用 `state.song_now`。**
- **不要改 `state` 指向的对象**（全是 const 指针）。
- **`lane_down` 只用于显示。**
- **不要在画面里改轨号。**
- **不要在屏幕里 `present`。**
- **不要动 `make_playfield()` 和 `src/platform/**`。** 轨道几何和触摸映射是双拇指适配的地基。

## 13. 已知的限制

- 主题是编译期的数据；换配色要改代码重编，没有换肤界面。
- 汉字图集之外的字符不显示：GB2312 里没有的字要先加进 `tools/bake_font_atlas.py` 的
  `EXTRA_CHARACTERS` 并重跑脚本。
- 触屏用户没有物理键可按，改键页对触屏不可用；触屏改键位走 `harker.conf` 的 `[keys]` 节。
- 非 4 列的谱面是「挑列」，挑掉的音符就没了。
- 只有 16:9 横屏；没有竖屏布局，也没有刘海、圆角、手势条的安全区。
- 离屏截图工具 `harker_shot`（`tools/shot/`）出打歌画面的十种状态、菜单各页、碎裂连帧和两张浮窗；
  加了 `--primitives` 画一张形状验收小图。
