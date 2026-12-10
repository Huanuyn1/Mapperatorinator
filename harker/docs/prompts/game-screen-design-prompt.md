# 提示词：给编码代理 —— 打歌界面(游玩画面)重做

> 本文件整段复制给编码代理即可。里面每条「项目现状」都标了文件路径和行号,可直接核对。
>
> **视觉方向不由这份提示词定。** 设计稿在 `docs/design/game-screen/`,流程和规矩在
> 那个目录的 `README.md`。**先读设计稿,再读这份提示词。**

---

## 一、任务

把**打歌界面**(`src/app/view.cpp`,游玩画面)按 `docs/design/game-screen/sketch-02.png`
重做。

现在这个画面是现代扁平霓虹:深蓝紫的**竖直**轨道、**等大的方块**音符、SDL 自带的
8×8 ASCII 字体画的 HUD(所以中文谱面标题显示不出来),HUD 上还摆着给开发者看的
信息(音频后端名、时钟误差、采样数、snaps)。

设计稿画的是这样(详细读图笔记在同目录的 `notes.md`,**先读那个**):

1. **没有背景** —— 底下是空的。
2. **画面上半部悬着一个面板**,画成透视的四边形,像 niri 那样浮空、带透明玻璃感;
   面板右上角是**歌曲信息**(曲名/作者,可能是中文)。
3. **面板里有两块分开的信息**:右上角是**歌曲信息**(曲名/作者,可能是中文),
   左侧是**得分信息**(分数、连击那些)。
4. **面板下沿往下是透视的路面**,四条轨朝观众方向散开。
5. **画面底部四个拟物 3D 的键**,一个对一个轨:梯形顶面 + 一条厚度(前脸),
   不是纯矩形。键是绿的,RGB(38,161,105)。

**这次要做的是把玩法画面改成设计稿画的那个样子。** 别的屏幕(菜单、暂停、结算、
3D 绑键台)不在这次范围内,除非设计稿明确画到了。

---

## 二、先读这些

1. `docs/design/game-screen/README.md` —— 流程和规矩
2. `docs/design/game-screen/sketch-02.png` —— **设计稿,照着画**
3. `docs/design/game-screen/sketch-02.rnote` —— **原图,准确的值从这里取**:
   ```sh
   python3 tools/rnote_to_png.py docs/design/game-screen/sketch-02.rnote --dump
   ```
   打印视口、每条笔画的颜色/线宽/点、每段文字的内容/位置/颜色。
   **别从 PNG 上目测颜色** —— 图上那个绿键是 RGB(38,161,105),记在 `notes.md` 里了。
4. `docs/design/game-screen/notes.md` —— **读图笔记:图里画了什么、哪些还没定、
   哪些数学能直接抄**
4. `docs/presentation-api.md` —— 表现层的契约
6. 仓库根目录的 `CLAUDE.md` —— 分层硬规则

`notes.md` 第三节列了八个图里没说清的问题(面板里放什么、判定线在哪、音符长什么样、
玻璃感能做到什么程度……)。**那八个要么问用户,要么在交付说明里写明你是怎么定的
以及为什么。** 不要闷头猜。

---

## 三、硬约束

1. **不改 `src/core/**`。** 判定、时钟、混音不在这次范围内,而且不能为了画面方便
   去动它们。判定走整数微秒、只吃 lane 整数,画面碰不到它。
2. **画面不参与判定。** 判定只在 `Session::advance` 里发生。
3. **位置只用 `state.song_now` 推**,不用 `host_now_ns`。
4. **不改 `ViewState` 指向的对象**(全是 const 指针)。确实需要新数据就在
   `ViewState` 里加字段并在 `App` 里填 —— 但**先问**,因为 `ViewState` 是契约。
5. **屏幕文件里不出现 `SDL_Render*`、不出现字面量颜色、不自己 `present`。**
   要画走 `Frame::paint`,配色走 `Frame::theme`,呈现只有 `Environment::present()`
   一处。
6. **不新增构建依赖。** 只用已链接的 SDL3 核心。字体走烘焙好的位图 atlas,
   PNG 用核心的 `SDL_LoadPNG`,**不要引 SDL3_ttf / SDL3_image / SDL3_gpu**。
7. **中文必须能显示。** 用 `Resources::regular()`(带 CJK 的烘焙 atlas),
   不要用 `Paint::debug_text` —— 那是 SDL 的 8×8 ASCII,只支持 ASCII。
   改了要显示的中文,重跑 `python3 tools/bake_font_atlas.py` 并把 PNG 和
   `src/app/font_atlas_data.hpp` 一起提交。
8. **判定语义不许动。** `sync_results()`、`note_state_`、判定窗口常量、歌曲时钟,
   一行都不改。这次只改"长什么样"和"怎么落到屏幕上"。

---

## 四、项目现状(已核实,可直接采信)

### 1. 呈现层现在的样子

```
Environment      src/app/environment.{hpp,cpp}   67 行
  拥有:渲染器、画布尺寸、Theme、Resources、Paint、时钟、屏幕栈、present
Paint            src/app/paint.{hpp,cpp}         94 行   唯一调 SDL_Renderer 的地方
Theme            src/app/theme.{hpp,cpp}        119 行   全部颜色和共享尺寸
Resources        src/app/resources.{hpp,cpp}    111 行   三套字体 + 贴图缓存
Screen           src/app/screen.hpp               48 行   屏幕的接口
  View           src/app/view.{hpp,cpp}         218 行   ← 这次要改的
  Menu / Overlay / Retro3DView                   各自的屏幕
```

### 2. 屏幕接口(`src/app/screen.hpp`)

```cpp
struct Frame {
  Paint& paint;
  const Theme& theme;
  Resources& resources;
  std::int64_t now_ns = 0;
  int width = 1280;
  int height = 720;
};

class Screen {
 public:
  virtual void draw(Frame& frame) = 0;
  virtual void update(std::int64_t) {}
  virtual bool handle_event(const platform::InputEvent&) { return false; }
  virtual bool modal() const { return false; }
};
```

`Environment::draw()` 画底层屏幕,再画叠在上面的窗口;`Environment::present()`
是**唯一**调 `SDL_RenderPresent` 的地方(`environment.cpp:42`)。输入按
`Environment::dispatch()` 派发:最上面的窗口先拿,没有窗口才给底层屏幕。

### 3. Paint 的原语(`src/app/paint.hpp`)

```
clear  fill  frame  ring  gradient  texture(×2)  geometry  clip  debug_text
```

**`geometry(const SDL_Vertex*, int count)` 一次能画多个带逐顶点颜色的三角形** ——
这是做透视梯形、渐变、粒子的入口,而且**一次调用可以画完所有音符**。

### 4. Theme 是普通数据,不是常量(`src/app/theme.hpp`)

`Surface`(98 窗体/玻璃/桌面)、`Terminal`(磷光终端)、`Lane`(四条轨的颜色)、
`Game`(玩法画面的轨道、音符、判定线、文字)、`Grade`(判定弹字)、`Metrics`
(窗口控件的尺寸)。`Environment::theme()` 返回**非 const 引用**,所以运行时换
第二套配色(高对比、夜间)不用碰任何屏幕。

### 5. 玩法画面现在怎么画(`src/app/view.cpp`)

- 轨道:`Playfield::field_x()` 居中,`platform::Playfield::kLaneWidth = 110`
- 音符:`fill()` 画的等大矩形,长按的尾巴是同色按比例调暗(`view.cpp:26` 的 `dim()`)
- 下落速度:`kPixelsPerSecond = 720`,乘以玩家的 `scroll_speed`
- 判定线:`kLineY = 610`
- HUD:`Paint::debug_text` —— **ASCII only,中文显示不出来**
- HUD 内容:分数、连击、四个判定数、平均偏移、**音频后端名、时钟误差、采样数、snaps**

### 6. 一个会碰到平台层的地方

`src/platform/playfield.hpp` 的 `lane_at()` 是**线性分轨**,轨道收窄成透视的话,
触摸映射要改成灭点射线法 —— **那会动到 `src/platform/`**,是这次改动唯一越出
`src/app/` 的地方。改它之前先想清楚:判定线上方(玩家提前按)的手感会变,
`tests/core_tests.cpp` 里 `test_playfield_lane_geometry` 的断言也要跟着改。

**如果设计稿只是改外观不改轨道的形状,就不要碰它。**

---

## 五、自由度地图:改什么落在哪

| 想改什么 | 落在哪 | 备注 |
| --- | --- | --- |
| 配色 | `theme.hpp` | 改一处全局生效;也可以运行时换 |
| 字体 | `resources.cpp` | 三个面已分开 |
| 新画法 | `paint.cpp` | 加原语只加一处 |
| 贴图 | `Resources::texture(path, smooth)` | 解码一次缓存 |
| 玩法画面的画法 | `view.cpp` | 这次的主要战场 |
| **尺寸** | **现在还在 `view.cpp` 的 constexpr 里** | 轨道宽 110、判定线 610、音符高 26、下落速度 720 —— 这次一并搬进 `Theme::Game`,以后改布局是改数据不是改代码 |

---

## 六、怎么做

1. **读设计稿**:`sketch-*.png` 看布局,`notes.md` 看数值和规则。
2. **先做不需要新图元的部分**:配色搬进 `theme.hpp`、HUD 换字体、开发者信息
   收进一个 debug 开关。做完截一张图,和设计稿对照。
3. **再做需要新图元的部分**:需要斜角、渐变、曲线、贴图时,在 `paint.cpp` 里
   加原语,不要在 `view.cpp` 里直接调 SDL。
4. **HUD 里的开发者信息**(音频后端名、时钟误差、采样数、snaps)收进一个开关 ——
   `ViewSettings` 里已经有 `show_fps` 这个先例,照着加一个 `debug`。
5. **尺寸搬进 `Theme::Game`**,让布局以后是数据不是代码。
6. 每一步都截图对照。

**图和文字都说不清的地方,停下来问,不要猜。** 视觉方向的取舍不自己定。

---

## 七、性能

现在玩法画面每帧约 **30–40 次绘制调用**(轨道 4 + 分隔线 4 + 判定线 1 + 音符
~10–20 + HUD ~10 + 弹字 2)。

- 音符改成带透视的梯形后,**用 `Paint::geometry` 一次画完所有音符**,调用数不该涨。
- 全屏效果(CRT 扫描线、暗角、玻璃反光)如果要做,**预生成成一张贴图**,每帧 1 次
  `Paint::texture`。`Theme::Surface` 里的 `glass_scanline` / `glass_glare` /
  `glass_shade` 已经是现成的颜色(`retro3d_view.cpp` 里有一份手画玻璃的先例可抄)。
- 老硬件和手机都要能跑(见 `model-clever-nebula.md`)。**每帧几百次 draw call
  是不行的。**

---

## 八、验收

1. `ctest --test-dir build` 和 `ctest --test-dir build-core` 全绿
2. `./build/harker --headless --autoplay --backend null` 能跑完
3. **截图**:实际运行的画面和设计稿对照;中文能显示;HUD 里没有开发者信息
4. 每帧的绘制调用数记一笔,和改之前比
5. 键盘、鼠标、触摸都能用(`lane_down` 的高亮、判定弹字、长按的尾巴)

---

## 九、不做什么

- 不改启动菜单、暂停窗口、结算窗口、3D 绑键台(除非设计稿画到了)
- 不改判定、时钟、混音
- 不引入第三方库
- 不顺手重构没被设计稿碰到的代码
- 不自己决定视觉方向

---

## 附:相关的旧文档

`docs/prompts/win98-game-skeuo-prompt.md` 是**透视下落 + 拟物化**的规格(572 行)。
它写于呈现层重构之前,里面的行号可能已经过期;而且「整屏 CRT 化」还是「只做壳」
这个方向**还没定**,那次做拟物化的计划是暂缓的。这次做的是设计稿定的这一版,
两者不要混着做 —— 但那份文档里的**数学、性能预算、输入映射的推导**仍然有效,
透视那部分要做的时候可以参考。
