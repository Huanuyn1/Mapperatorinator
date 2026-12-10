# 各层的可移植性

这份文档写给**接手某个平台的人**:现在这个仓库里,哪些东西能原样搬走,哪些要重做,搬的时候要注意什么。

已核实的数字和文件路径都在下面,可以直接对着看代码核对。

**和另一份文档的分工**:本文是**交接指南**——接一个平台要做什么、按什么顺序做、坑在哪。各层的规模数字只有本文末尾的「各层规模一览」记一份。**评估和整改台账**(哪些问题已经修、哪些还没做、依据哪个提交、优先级怎么排)在 `docs/cross-platform-porting-review.md`。

---

## 一句话结论

| 层 | 行数 | 能无痛移植吗 |
| --- | --- | --- |
| `src/core/` 判定核心 | 1152 | **能,一行不改** |
| `src/app/` 前端(画面、菜单、3D 控制台) | 5862 | **能,前提是目标平台有 SDL3 核心、素材能打包** |
| `src/platform/` 平台层 | 1549 | **要按目标做**,但通用层一个系统头都不碰 |

**碰系统头的地方只有五个文件,每个只属于一个平台**:`platform/linux/audio_alsa.cpp`(`<alsa/asoundlib.h>`)、`platform/linux/audio_pipewire.cpp`(`<pipewire/pipewire.h>`、`<spa/utils/result.h>`)、`platform/posix/host_time_posix.cpp`(`<time.h>`)、`platform/windows/host_time_windows.cpp`(`<windows.h>`)、`platform/macos/host_time_macos.cpp`(`<mach/mach_time.h>`)。通用层(`platform/host_time.cpp` 和 `platform/desktop/`)一个系统头都不碰,前端一行原生 API 都没有。

时钟为什么分成三层,见 `src/platform/host_time.hpp` 的注释:host 域是 SDL 的 tick 域,输入事件时间戳就在这个域里;平台自己的单调时钟是另一个域,各平台的音频后端报的时间戳在那个域里;两者之间的换算是常数偏移,测一次缓存起来。

---

## 第 1 层:`src/core/` —— 无痛,一行不改

规模见末尾「各层规模一览」。

**全部 include 只有 C++ 标准库**(`algorithm` `array` `atomic` `charconv` `cstdint` `fstream` `istream` `stdexcept` `string` `string_view` `system_error` `vector`)。没有 SDL、没有系统头、没有 OS 调用。

这里面是:谱面解析(`chart.cpp`)、整数时间判定(`judge.cpp`)、输入时序(`session.cpp`)、歌曲时钟(`song_clock.cpp`)、混音(`mixer.cpp`)、回放录制(`replay.cpp`)。

**为什么它必须不动**:「同一份输入在任何机器上逐音符一致」是硬指标,判定走整数微秒(`core/time.hpp`),不经过浮点。回放/录制存的也是 lane 整数(`core/replay.cpp` 写的是 `time,lane,down`)。所以判定一旦和画面耦合(比如让判定用画面上的位置),这条指标就废了。

**已有的跨平台证据**:这个 target 可以单独编译(`cmake -S . -B build-core -DHARKER_BUILD_GAME=OFF`),`ctest --test-dir build-core` 全绿,不依赖任何图形库。

**移植成本:零。**

---

## 第 2 层:`src/app/` —— 无痛,前提两条

规模见末尾「各层规模一览」。

### 它依赖什么

**只有 SDL3 核心**,约 55 个符号,按用途分:

| 用途 | 用到的 SDL3 API |
| --- | --- |
| 渲染 | `SDL_Renderer` `SDL_Texture` `SDL_RenderClear` `SDL_RenderFillRect` `SDL_RenderTexture` `SDL_RenderPresent` `SDL_RenderDebugText` `SDL_SetRenderDrawColor` `SDL_SetRenderDrawBlendMode` `SDL_SetRenderScale` `SDL_SetTextureColorMod/AlphaMod/BlendMode/ScaleMode` |
| 位图 | `SDL_Surface` `SDL_CreateSurface` `SDL_FillSurfaceRect` `SDL_MapRGBA` `SDL_GetPixelFormatDetails` `SDL_GetSurfacePalette` `SDL_GetTextureSize` `SDL_DestroySurface` |
| 图片 | `SDL_LoadPNG`(SDL3 **核心**自带,不是 SDL3_image) |
| 音频解码 | `SDL_LoadWAV` `SDL_CreateAudioStream` `SDL_GetAudioStreamData` `SDL_PutAudioStreamData` `SDL_GetAudioStreamAvailable` `SDL_FlushAudioStream` `SDL_BlitSurfaceScaled`(都是核心,不是 SDL3_mixer) |
| 窗口/输入 | `SDL_Init` `SDL_GetTicksNS` `SDL_GetBasePath` `SDL_GetError` `SDL_GetScancodeFromKey` `SDL_GetScancodeName` `SDL_Keycode` `SDL_Scancode` |

**刻意没有用的东西**(这是为移动端省下的重量):

- **没有 SDL3_ttf** —— 字体是**烘焙好的位图 atlas**(`assets/y2k/fonts/`),所以移动端不用带字体解析器。
- **没有 SDL3_image** —— PNG 走核心的 `SDL_LoadPNG`。
- **没有 SDL3_gpu / SDL3_render 扩展** —— 全部走 `SDL_Renderer` 的软件/GL 后端。
- **没有 SDL3_mixer** —— 只解 WAV。

### 前提 A:目标平台的 SDL3 要支持上面这些

主要是:**有 `SDL_Renderer`**、**`SDL_LoadPNG` 可用**、**硬件键盘事件带 `SDL_Scancode`**(菜单和键位表靠它)。

如果目标平台上的 SDL3 移植缺了哪一块,受影响的是哪一部分:

| 缺什么 | 谁坏掉 |
| --- | --- |
| `SDL_LoadPNG` | 菜单的字体 atlas、壁纸、3D 键帽贴图全加载不了(会退回内置 debug 字体,还能跑) |
| 硬件键盘事件 | 键位重绑只能用触摸/鼠标,菜单里那套按数字键的画笔用不了 |
| `SDL_Renderer` | 整个前端没法跑 —— 这是硬前提 |

### 前提 B:素材要能打包

运行时只读这几个文件(其余素材目前没接):

```
assets/y2k/fonts/ms-sans-serif/atlas-bold-11.png
assets/y2k/fonts/departure-mono/atlas-mono-11.png
assets/y2k/fonts/cjk/atlas-cjk-14.png
assets/y2k/web-window/wallpapers/*.png     (菜单的壁纸)
```

找素材的顺序(`src/app/resources.cpp` 的 `Resources::dir()`):

1. 环境变量 `HARKER_ASSETS`
2. 编译进去的 `HARKER_ASSET_DIR`(CMake 里定义)
3. `SDL_GetBasePath()/assets/y2k` —— 也就是**可执行文件旁边**

**移动端要注意**:APK / HAP 里的文件不能直接当普通文件读(是压缩包内的条目)。两条路:

- 把素材解压到应用的数据目录,然后用 `HARKER_ASSETS` 指过去;
- 或者改 `Resources::dir()` 背后的查找第三步,换成平台自己的资源读取。

桌面端不用管,现在这样就能跑。

### 一个功能缺口(不是移植问题)

`src/app/retro3d_view.cpp` 的 3D 键帽控制台靠**数字键 1-4 选笔刷**(`SDLK_1`..`SDLK_4`)。**纯触摸设备上没有硬件键盘,这一块玩法不存在**,键位重绑得另想办法(比如长按弹出虚拟键盘)。要求文档 `model-clever-nebula.md` 里没提这一条,但移动端一定会撞上。

### 移植成本

代码:零。**要额外做的是打包素材 + 目标平台的音频后端 + 输入桥。**

---

## 第 3 层:`src/platform/` —— 要按目标做

规模见末尾「各层规模一览」。

分三块看:

### 3.1 平台无关的,原样带走

| 文件 | 说明 |
| --- | --- |
| `input.hpp` | 输入事件的形状。**但它 `#include <SDL3/SDL_keycode.h>`,`InputEvent::key` 是 `SDL_Keycode`** —— 名义上中立,实际带着 SDL 的键码词汇 |
| `keymap.hpp/.cpp` | 物理键名 → 虚拟轨的绑定(纯字符串) |
| `playfield.hpp` | 轨道几何。画面和输入共用,保证手指按在画出来的那条轨上 |
| `host_time.hpp` | 单调时钟。`host_now_ns()` 是 SDL 的 tick 域(输入事件时间戳就在这个域里);`native_now_ns()` 是平台自己的单调时钟,每平台一份实现;`host_from_native_clock()` 把前者换算到后者 |
| `audio_output.hpp` | 音频后端的**接口**(`AudioOutput`、`ClockMailbox`) |
| `ring_buffer.hpp` | 无锁环(在 core 里,这里只是提一句) |
| `null/audio_null.cpp` | 假设备,给没声卡的机器和自动化测试用 |

### 3.2 SDL 窗口 + 输入:`platform/desktop/`

`desktop/sdl_host.{hpp,cpp}`(窗口、`SDL_Renderer`、把 SDL 事件变成 `InputEvent`)和 `desktop/keymap_sdl.{hpp,cpp}`(把键名解析成 SDL 的 scancode)。

**它们是用 SDL 写的,所以任何有 SDL3 的目标都能用** —— 包括安卓和鸿蒙。`desktop` 这个目录名其实名不副实,它就是"SDL 那一层"。

**但输入桥要按目标改**,这是移植里最容易出错的地方:

- **安卓**:SDL 3.4.22 的安卓后端用 `SDL_SendTouch()` 上报,然后用 `SDL_GetTicksNS()` **补**时间戳。如果事件已经在系统队列里等了一帧,60Hz 下就多算约 16.7 ms。要求文档 `model-clever-nebula.md` 第 19 行专门讲了这件事:**安卓输入桥要把原始的 `MotionEvent` 发生时间和触点 ID 一路传下来**。
- **鸿蒙**:SDL 的鸿蒙移植已经转发 `event.timeStamp`,但触摸时钟和音频时钟的原点、休眠行为仍要在真机上核对。

### 3.3 音频后端:每个目标一套

| 目标 | 现状 |
| --- | --- |
| Linux 桌面 | PipeWire(默认)、ALSA(回退)、null(假设备)—— 已有 |
| Windows | WASAPI —— **没有** |
| macOS | Core Audio —— **没有** |
| 安卓 | Oboe / AAudio —— **没有** |
| 鸿蒙 | OHAudio —— **没有** |

每个后端一个文件,实现 `AudioOutput` 接口的四个方法:`start()` `stop()` `clock()` `name()`/`last_error()`。

**加一个后端的完整步骤**:

1. 在 `src/platform/<目标>/` 下写一个 `audio_<目标>.cpp`,实现 `AudioOutput`;
2. 在 `src/platform/audio_backends.hpp` 里加一行工厂声明,用 `#if defined(HARKER_AUDIO_XXX)` 包起来;
3. 在 `src/platform/audio_output.cpp` 的工厂里加一个分支;
4. 在 `cmake/Dependencies.cmake` 的 `harker_add_audio_backends()` 里加一个分支,找到依赖就 `target_sources()` 加进去并定义 `HARKER_AUDIO_XXX`。

**报时间戳时注意域**:后端报的是平台自己的单调时钟,要用 `host_from_native_clock()` 换算到 host 域再填进 `ClockSample::host_ns`。Windows 的 `IAudioClock` 数的就是性能计数器,macOS Core Audio 的 host time 数的就是 `mach_absolute_time`,对应的 `native_now_ns()` 已经写好了。

**`src/core/` 和 `src/app/` 一行都不用改。**

---

## 三个必须写进交接的坑

### 1. 素材路径在移动端不成立

见上面「前提 B」。桌面端用 `SDL_GetBasePath()/assets/y2k` 就够,移动端必须显式处理。

### 2. 汉字图集只收录指定文件里出现过的字

`tools/bake_font_atlas.py` 的 `CJK_SOURCES` 只有两个文件:

```python
CJK_SOURCES = ["src/app/menu_text.hpp", "src/app/overlay_text.hpp"]
```

**图集里没有的字会被静默跳过**(`skeuo::Font::draw` 里 `if (index < 0) continue;`),画出来是残缺的 —— 比如「已暂停」会只显示中间的「暂」字,「重新开始」会只显示「开始」。

**改了文案就要重跑 `python3 tools/bake_font_atlas.py`**,然后把 PNG 和 `src/app/font_atlas_data.hpp` 一起提交。

另外:**汉字已经改成抗锯齿烘焙了**,不要改回硬阈值(`draw.fontmode = "1"`)。14 像素的汉字笔画只有一像素宽,砍成一位深笔画就断了,整屏都认不出来。拉丁的像素字体保持硬边不变,那是刻意的。

### 3. 输入时间戳不能信 SDL 补的那个

见上面 3.2。安卓上尤其要紧 —— 这直接决定手感。

---

## 交接清单:谁接哪个平台,按这个顺序做

### 接安卓

1. 写 `src/platform/android/audio_oboe.cpp`(Oboe,优先 AAudio 低延迟回调),按 3.3 的四步接进工厂;
2. 写安卓的输入桥,把 `MotionEvent` 的发生时间和触点 ID 传下来,别用 SDL 补的时间戳;
3. 处理素材打包(APK 里的文件不能直接读);
4. 触摸设备上没有硬件键盘 → 3D 键帽控制台的数字键要另想办法;
5. 桌面端的 `desktop/sdl_host.*` 大概率能直接用(SDL 的安卓后端提供窗口),但输入映射要按安卓的键名和触摸重做。

### 接鸿蒙

(这份不是写给当前维护者的,是留给接这个平台的人的)

1. 音频:`src/platform/harmony/audio_ohaudio.cpp`,按 3.3 的四步接进工厂;
2. 窗口:鸿蒙那边是 **ArkTS 的 `UIAbility` 做外壳 + `XComponent` 承载 C++ 画面**,SDL 的鸿蒙移植负责渲染和输入;
3. **SDL 版本要换**:截至 2026-12-06,鸿蒙移植刚合进 SDL 上游 `main`,稳定版 3.4.22 还没收录 —— 要用含该移植、通过真机测试的提交。**不用改代码**,`cmake/Dependencies.cmake` 已经留了口子:`cmake -S . -B build -DHARKER_SDL3_GIT_TAG=<commit>` 填了就从 git 按那个提交拉 SDL,不填仍然走锁定的 3.4.22 tarball(桌面和 Android 继续用它,构建照样可复现)。**具体填哪个提交由接鸿蒙的人自己定,这个项目不预设**;
4. 输入:触摸时钟和音频时钟的原点、休眠行为要在真机上核对(要求文档第 19 行);
5. 上面「三个坑」全部适用。

### 接 Windows / macOS

最省事的一档:前端和 core 一行不改,只补一个音频后端(WASAPI / Core Audio)。

---

## 附:各层规模一览

```
src/core/      1152 行 / 14 文件   只依赖 C++ 标准库
src/platform/  1549 行 / 21 文件   通用层只依赖 SDL3 + 标准库,系统头只在 5 个平台专属文件里
src/app/       5862 行 / 36 文件   只依赖 SDL3 核心
```

**这一节是全仓库唯一记精确行数和文件数的地方。**别的文档只写数量级,不要在别处再抄一份——app 层一动这些数就过期,抄几份就错几份。（行数截至提交 d2bfa64，含并入的表现层重构。）

要自己量:

```bash
cat src/core/*.cpp src/core/*.hpp | wc -l
cat src/platform/*.cpp src/platform/*.hpp src/platform/*/*.cpp src/platform/*/*.hpp | wc -l
cat src/app/*.cpp src/app/*.hpp | wc -l
```
