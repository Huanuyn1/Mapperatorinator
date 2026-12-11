# 离屏截图工具

把程序画出来的画面存成 PNG,**不开窗口、不需要 X 显示、不往桌面上弹东西**。

```sh
cmake -S . -B build
cmake --build build --target harker_shot
mkdir -p build/shot/out
SDL_VIDEODRIVER=offscreen ./build/harker_shot build/shot/out
```

出来的图在 `build/shot/out/` 里:

| 文件 | 是什么 |
| --- | --- |
| `idle.png` | 空的打歌画面 |
| `in-key.png` | 两个音符进了判定区 |
| `judged.png` | 一个和弦刚被判掉(四种判定色) |
| `judged-100ms.png` | 同一个和弦 100 毫秒后(在褪) |
| `held.png` / `held-long.png` | 长按按住中 |
| `released-early.png` | 长按提前松开(尾巴还留在场上,变灰) |
| `debug.png` | 带开发者信息 |
| `chinese.png` | 中文界面 |
| `quality-1.png` | 同一个瞬间，路后面的可视化用轻量档 |
| `quality-0.png` | 同一个瞬间，关掉可视化 |
| `countdown.png` | 开打前的倒计时 |
| `menu*.png` | 菜单的各个页面 |

每张图下面会打印这一帧用了多少次绘制调用(`draw calls`)。**这个数是「原语数」,
不是 SDL 调用数** —— `Paint::frame` 记 4 次,实际发 8 条 SDL 命令。

## 菜单的图要准备软盘

菜单的软盘架读的是 `harker.conf` 里 `[menu] music_dir` 指向的目录(默认 `./music`)。
想出带软盘的图,先造一份假的:

```sh
python3 tools/shot/make_music.py build/shot/music
```

然后让程序读那个目录:在 `harker.conf` 里写 `[menu] music_dir build/shot/music`,
或者在运行前设 `HARKER_ASSETS` 之外的路径。工具本身在 `build/shot/music` 里放的
就是这些假包。

## 它画的是什么

`tools/shot/shot.cpp` 直接用 `Environment` / `Menu` / `View` 造帧:建一个
**隐藏的** SDL 窗口和一个 **software 渲染器**,把状态摆好,调 `env.draw()`,再用
`SDL_RenderReadPixels` + `SDL_SavePNG` 存下来。

因为走的是和游戏一样的 `Environment` / `Paint` / `Theme`,图里就是程序真正画的东西 ——
包括颜色、字体、圆角、扫描线那些细节。

打歌画面的图里还有路后面的可视化。它是反馈缓冲,画的是「上一秒半的音乐留下什么」,所以工具
自己合成一段 120 BPM 的音轨(鼓、贝斯、镲、铺底)喂给它,并且在存图前先按 60 帧一秒画 90 帧。
`countdown.png` 没有音乐,画面里也就没有光流。

**用 software 渲染器是有意的**:它不依赖显卡,慢机器和无显示器的机器上都能跑。
代价是比真实渲染慢,画面的锯齿也和真实渲染略有不同。
