# 打歌界面(游玩画面)的设计约定

这个目录放**打歌界面**的设计稿。视觉方向由用户定,编码代理只负责照着实现,
不自己发挥。

## 目录里放什么

```
docs/design/game-screen/
  sketch-01.rnote     示意图的源文件(rnote 里画的)
  sketch-01.png       从 rnote 导出的图 —— 编码代理看的是这个
  notes.md            图里说不清的东西:尺寸、状态、交互、数值
  implemented-01.png  照着 sketch-02 做出来的实机画面(验收时截的)
```

## 规则

### 1. 原图和 PNG 都要给做事的人

`.rnote` 是 gzip 压缩的 JSON:笔画、颜色、文字、坐标全在里面。
**PNG 是给它看的,`.rnote` 是给它的数据。** 两个都要给:

- **改了设计就重新渲染一张 PNG**,和 `.rnote` 一起提交。
  渲染不用手工导出:`python3 tools/rnote_to_png.py docs/design/game-screen/sketch-02.rnote`
  会读出笔迹、颜色和文字,画成同名 PNG。
- PNG 的文件名跟 `.rnote` 对上:`sketch-02.rnote` ↔ `sketch-02.png`。
- **精确的颜色和坐标要从 `.rnote` 里取,不要从 PNG 上目测**:

  ```sh
  python3 tools/rnote_to_png.py docs/design/game-screen/sketch-02.rnote --dump
  ```

  打印出视口、每条笔画的颜色/线宽/点、每段文字的内容/位置/颜色。
  图上那个绿键到底是 `#26a169` 还是 `#2aa069`,PNG 上分不出来,`.rnote` 里是准的。

### 1.1 谁做什么

| 谁 | 拿什么 |
| --- | --- |
| 人 | `.rnote`(在 rnote 里画) |
| 编码代理 | **`.rnote` + PNG + `notes.md`** —— PNG 用来理解布局和意图,`.rnote` 用来取准确的值,`notes.md` 用来读文字规则 |

### 2. 一次设计一个编号,旧的留着

改设计是**新增** `sketch-02`,不是覆盖 `sketch-01`。这样"第一版长什么样"不会丢,
回头能对比。编号两位,不够了就三位。

### 3. 图定样子,文字定规则

- **PNG 说**:什么东西画在哪、长什么样、哪些元素在一起。
- **`notes.md` 说**:具体数值、什么时候出现/消失、按下什么样、跟别的元素什么关系。

图和文字对不上时,**以文字为准**,并且回头把图改对。

### 4. 编码代理不自己发挥

- 图里明确画了的,照着做。
- 图里没画但必须有的(比如没画出来时的兜底),沿用现有画法,并在交付说明里
  单独列出来:"这些是我补的,原图没有"。
- **图和文字都说不清的,停下来问,不要猜。** 猜错一版要返工,问一句就完了。
- 视觉方向上的取舍(要不要透视、要不要 CRT、配色偏哪边)**不自己定**。

### 5. 实现的落点

设计定了之后,改动落在这些地方(详细说明见 `docs/presentation-api.md`):

| 改什么 | 落在哪 |
| --- | --- |
| 配色 | `src/app/theme.hpp` |
| 画法(新的图元) | `src/app/paint.cpp` |
| 字体、贴图 | `src/app/resources.cpp` |
| 玩法画面的画法 | `src/app/view.cpp` |
| 尺寸(轨道宽、判定线位置、下落速度) | 现在还在 `view.cpp` 的 constexpr 里,做这次改动时一并搬进 `theme.hpp` 的 `Theme::Game` |

**不动 `src/core/**`(判定、时钟、混音)。** 不改 `ViewState` 指向的对象;
确实需要新数据就加字段,并在 `App` 里填 —— 但要先问,因为 `ViewState` 是契约。

### 6. 验收看截图

界面改动不看截图等于没做。改完要:

- 截一张实际运行的图,和设计图对照;
- 中文字用烘焙的字体图集(`resources.regular()`),不要用 `paint.debug_text`
  —— 那个是 SDL 的 8×8 ASCII,中文显示不出来;
- 每帧的绘制调用数要记一笔(现在玩法画面约 30–40 次)。加透视后音符可以用
  `Paint::geometry` 一次画完,调用数不该涨;
- `ctest --test-dir build` 和 `ctest --test-dir build-core` 全绿,
  `./build/harker --headless --autoplay --backend null` 能跑完。

### 7. git

共用检出上的规矩见仓库根目录的 `CLAUDE.md`。特别提醒:**只 `git add` 自己动过的
文件,不要 `git add -A`**。
