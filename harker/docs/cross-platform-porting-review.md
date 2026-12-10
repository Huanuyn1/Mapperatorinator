# 跨平台移植评估：平台层与后端

这份文档评估当前代码库移植到 Windows、macOS、Web、移动端的可行性，指出平台层（`src/platform/`）和后端设计上会阻碍移植的问题，并给出按优先级排序的整改建议。

**和另一份文档的分工**：本文是**评估与整改台账**——哪些问题已经修、哪些还没做、依据哪个提交、优先级怎么排。**交接指南**（接一个平台要做什么、按什么顺序做、坑在哪）在 `docs/portability.md`；各层的规模数字只有那份文档记一份精确值，本文只写数量级。

## 0. 范围与基准

| 项 | 说明 |
| --- | --- |
| 评估对象 | `src/core/`、`src/platform/`、`src/app/`、`CMakeLists.txt`、`cmake/Dependencies.cmake` |
| 目标平台依据 | 根目录 `model-clever-nebula.md`（原始选型文档）：Android、鸿蒙手机、鸿蒙 PC、Windows、macOS、Linux（含 ARM / LoongArch64） |
| 行号基准 | 本文的行数是**本分支**测的。本分支已经并入了表现层重构（`3793863` 起），所以 `src/app/` 是重构后的结构；P0 里的对照列仍按重构前后给。**精确的规模数字只有一处**：`docs/portability.md` 的「各层规模一览」 |
| main 的状态 | `ef1b2d5`（含 `3346454`）。表现层重构和本分支的平台层修复都还没进 main |
| 本分支相对 main 的改动 | 平台层：`60bd937`（host 时钟分层）、`f66f957`（时钟邮箱内存序 + 回放行尾）、`95c6a65`（音频解码挪到平台层 + SDL 来源可切换）。表现层：`3793863` / `d151eea` / `ce5fe44` / `52a6b38` / `b163b07`（收进 Environment + Paint） |
| 验证方式 | `cmake --build build` 全绿；`ctest` 3/3 绿；`--headless --autoplay` 判定 59/59；SDL 时钟行为对照 SDL 3.4.22 源码 `src/timer/unix/SDL_systimer.c` |

未实际在 Windows/macOS/ARM 上编译过（当前只有 Linux x86-64 工具链），本文中关于这些平台的判断来自代码结构与所用 API 的平台支持情况，不是实测结论。

---

## 1. 结论摘要

**平台层和后端不是移植的障碍，反而是本项目结构上做得最好的部分。真正会拖后腿的是渲染层——它不在 `src/platform/` 里，而在 `src/app/`。**

代码规模（**精确数字以 `docs/portability.md` 的「各层规模一览」为准**，本文只写数量级）：

| 层 | 规模 | 平台耦合 |
| --- | --- | --- |
| `src/core/` | 约 1100 行 | 无。零 SDL、零 OS 头文件 |
| `src/platform/` | 约 1500 行 | 有，但收敛在明确的抽象后面 |
| `src/app/` | 约 5900 行 | 绘制逻辑与 SDL 耦合，但耦合面很窄（见 P0） |

按目标平台估算的移植工作量：

| 目标 | 难度 | 主要工作量 |
| --- | --- | --- |
| Windows / macOS（继续用 SDL3） | 低 | 补音频后端。构建阻塞已解（P1 已修） |
| Linux（含 ARM / LoongArch64） | 低 | 已有 PipeWire / ALSA，只需源码构建验证 |
| Android（SDL3 + Oboe） | 中 | 音频后端 + 资源打包 + **触摸时间桥（P2）** |
| 鸿蒙手机 / 鸿蒙 PC | 中高 | **SDL 换到上游 main（P3，机制已备，提交由接手方填）** + OHAudio + XComponent 外壳 |
| Web（Emscripten + SDL3） | 中高 | 上述全部 + 线程与虚拟文件系统 |
| 自绘后端（Metal / Vulkan / 原生 Canvas / WebGL） | **低** | 一个适配器 + 15 处调用点替换（P0，表现层重构已推进大半） |

目标平台清单来自根目录的 `model-clever-nebula.md`（原始选型文档），本文的优先级按那份文档排。

**注意**：`model-clever-nebula.md` 里的目标平台全在 SDL3 覆盖范围内（Win / macOS / Linux / Android / iOS / 鸿蒙都有 SDL3 移植）。所以渲染层抽象**不是移植的必要条件，只是保险**——前提是将来要用非 SDL 的渲染路径（原生 Metal 深度调优、WebGPU、自定义合成器）。这条优先级应该排在 A 线（平台层）和 C 线（Android / 鸿蒙工程）后面。

---

## 2. 已经做对的地方

先说这些，因为它们是"平台层可以信任"这个判断的依据。

### 2.1 `src/core/` 零平台泄漏

`src/core/` 里没有任何 `SDL`、`unistd`、`sys/*`、`windows.h`。谱面、判定、回放、时钟映射、混音全在这里，移植时一行都不用改。

### 2.2 `AudioOutput` 接口干净

`src/platform/audio_output.hpp:31-45` 定义了 `start` / `stop` / `clock` / `name` / `last_error` 五个方法，时钟通过纯数据结构 `ClockSample` 传递。新增 WASAPI / CoreAudio 只需要写一个 `.cpp`。

`ClockMailbox`（`src/platform/audio_output.hpp:57-86`）用 seqlock 发布时钟样本，音频线程写、游戏线程读，无锁。这个设计是对的。

### 2.3 后端注册是编译期宏 + 静态表

`src/platform/audio_output.cpp:14-22` 的 `kBackends` 表配合 `HARKER_AUDIO_PIPEWIRE` / `HARKER_AUDIO_ALSA` 宏，`cmake/Dependencies.cmake:76-106` 的 `harker_add_audio_backends()` 负责探测并注入。加一个平台 = 一条 CMake 分支 + 一个源文件，工厂和其他代码都不用动。`Dependencies.cmake:74-75` 的注释也是这么写的。

### 2.4 时钟换算是必需的，不是多余代码

`host_from_native_clock()`（`src/platform/host_time.cpp`）把 ALSA / PipeWire 的设备时间戳换算到 host 域。这个换算确实需要：

- SDL 在 unix 上用的是 `CLOCK_MONOTONIC_RAW`（SDL 3.4.22 `src/timer/unix/SDL_systimer.c:58`），不受 NTP 调频影响；
- ALSA 的 `snd_pcm_status_get_htstamp` 和 PipeWire 的 `pw_stream_get_nsec` 给的是 `CLOCK_MONOTONIC`，受 NTP 调频影响；
- 两者不是同一个时钟源，混用会导致判定随时间漂移。

原来这一段在 `host_time_sdl.cpp` 的注释里，现在那段文件删了，理由搬到了 `src/platform/host_time.hpp` 的注释里。

### 2.5 有 headless 模式

`--headless` + null 音频后端 + `--autoplay` / `--replay`（`src/app/main.cpp`）意味着核心逻辑可以在没有音频硬件、没有窗口的环境里跑。移植时能用它先验证 `core` 是对的——很多项目到移植阶段才发现缺这个。

### 2.6 `ViewState` 已经是现成的渲染模型边界

`src/app/view.hpp:19-34` 的 `ViewState` 把"画面每帧需要的全部数据"收敛成一个结构体，绘制代码只读它。这正是 P0 要用的接缝。

### 2.7 架构已经对着原始设计文档建好了

`model-clever-nebula.md` 提了三条具体要求，代码里都已经实现：

| 设计文档的要求 | 代码里的对应 |
| --- | --- |
| 「用系统记录的触摸发生时刻判定」「保留事件发生时间与游戏收到时间」 | `InputEvent` 分了 `event_ns` / `recv_ns` 两个字段（`src/platform/input.hpp:19-20`），`sdl_host.cpp` 分别填系统时间和本进程读到的时间 |
| 「后端定期取得播放位置及其对应的单调时刻」 | `AudioOutput::clock()` 返回 `ClockSample{frames, host_ns, rate}`（`src/platform/audio_output.hpp:41`）。WASAPI 的 `IAudioClock`、Core Audio 的 host time / sample time、Oboe 的 `AudioTimestamp`、OHAudio 的 `OH_AudioRenderer_GetAudioTimestampInfo` 都能填进这个形状 |
| 「打击音预解码，音频回调只混音」 | `src/app/app.cpp:112` 预先生成点击音，音频回调里 `Mixer::render`（`src/core/mixer.cpp:24`）只做混音，不解码 |

也就是说底层接口是按设计文档的形状建的，不需要为了移动端返工。剩下的缺口是 P2 和 P3 那种「具体平台的输入／构建」，不是架构问题。

### 2.8 host 时钟已经拆成了两层

原来的 `platform/host_time.hpp` 只有 `host_now_ns()` 和 `host_from_clock_monotonic()`。后者是 Linux 概念却声明在通用头里，实现放在 `desktop/host_time_sdl.cpp` 里——那个文件用了 `clock_gettime`，MSVC 没有，所以 Windows 构建在编译阶段就过不去。

现在（提交 `60bd937`）：

| 符号 | 含义 | 实现 |
| --- | --- | --- |
| `host_now_ns()` | SDL tick 域，所有平台统一 | `src/platform/host_time.cpp` |
| `native_now_ns()` | 平台自己的单调时钟 | `src/platform/{posix,windows,macos}/host_time_*.cpp` |
| `host_from_native_clock()` | 两个域之间的换算 | `src/platform/host_time.cpp` |

`host_now_ns()` 保持是 SDL 的 tick 域不能改——输入事件时间戳是 SDL 给的，必须同域。

**顺带的收获**：`native_now_ns()` 给了 WASAPI 和 Core Audio 一个现成的时钟来源（`IAudioClock` 数的就是性能计数器，Core Audio 的 host time 数的就是 `mach_absolute_time`）。加这两个后端时不用再想时钟域的问题。

---

## 3. 问题清单

### P0 — 渲染层没有抽象（但耦合面比想象窄得多）

**现象**

`src/app/` 里所有绘制都直接调 `SDL_Renderer`。`App` 这个类本身也绑死在 SDL 桌面宿主上：

- `src/app/app.hpp:3` — `#include <SDL3/SDL.h>`
- `src/app/app.hpp:131` — `std::unique_ptr<platform::SdlHost> host_;`

也就是说 `App` 持有的是一个**具体实现**，不是一个抽象宿主接口。

**表现层重构已经做掉了一大半**（`3793863` / `d151eea` / `ce5fe44`，已并入本分支）

那几个提交把表现层收进了一个环境里，其中 `src/app/paint.hpp` 是新的 `Paint` 类，注释写着「The only place that talks to SDL_Renderer」。重新测量重构前后：

| 口径（按出现次数计） | 重构前 `3346454` | 重构后 |
| --- | --- | --- |
| 绘制调用 `SDL_Render*(` | 23 | **7** |
| 渲染器状态 `SDL_SetRender*(` | 22 | **8** |
| **碰 `SDL_Renderer` 的小计** | **45** | **15** |
| 纹理状态 `SDL_SetTexture*(` + `SDL_UpdateTexture(` | 9 | 9 |
| 含 `SDL_Renderer` 的文件 | 12 | **9** |
| `SDL_Renderer` 出现次数 | 53 | **15** |

复现命令见第 5 节。**口径说明**：这一版文档之前写的「54」用的是更宽的口径（把纹理状态也算进去），拿它跟 15 对比是不对的；45 → 15 才是同一口径。

如果只数真正的绘制动作、不数渲染器状态，是 23 → 7；把 `SDL_SetRenderClipRect` 和 `SDL_SetRenderDrawBlendMode` 这类状态设置再排除掉，是 12。

**最后两行是另一个口径**：统计的是 `SDL_Renderer` 这个**类型名**出现在哪些文件、出现多少次，不是调用点。调用点 45 → 15，文件 12 → 9——这两个数不要混着比。

收进去的是 `Paint`（`clear` `fill` `frame` `ring` `gradient` `texture`×2 `geometry` `clip` `debug_text`）和 `Environment`（持有 renderer、画布尺寸、时钟、屏幕栈、唯一的 present）。同一次提交还引入了 `Theme`（颜色与度量的唯一真源）、`Resources`（图集与贴图缓存的唯一所有者）、`Screen` 接口。菜单、游戏画面、暂停结算、3D 绑键台现在都实现 `Screen`，自己不持有 renderer。

`src/core` 一行没动，判定语义没动。

（那次重构把 `src/app/` 从 5334 行 / 27 个文件变成 5862 行 / 36 个文件——这是两个提交之间的快照，不是现值；现值见 `docs/portability.md` 的「各层规模一览」。新增 environment、font、paint、resources、theme、screen 六个文件，删掉 assets.{hpp,cpp}。）

**还没做掉的**

1. **类型仍然是 SDL 的**：`SDL_FRect` 153 处、`SDL_Color` 83 处、`SDL_Texture` 20 处、`SDL_Vertex` 2 处，共 258 处类型提及散在 `paint` 之外。
2. **`Paint` 是具体类，不是接口**：它内部直接持有 `SDL_Renderer*`。要换后端，得把它变成抽象基类（或另加一个接口），再写一个 SDL 实现。
3. **宿主接口那半没动**：`app.hpp` 仍然 include `<SDL3/SDL.h>`，仍然持有 `std::unique_ptr<platform::SdlHost>`。
4. **原语比我原来估的多**：`geometry`（顶点自带颜色）和 `clip`（矩形裁剪）需要各自的实现，不能只靠 `fill_rect` + `texture` 拼出来。我原来提的 5 个方法不够。

**仍然重要的结论**

`retro3d` 的软件 3D 光栅器（近平面裁剪、平直着色、4x4 有序抖动、深度缓冲）是纯 C++，只碰 6 处 SDL，全在 `init()` 和 `draw()` 里。`skeuo` 的拟物复合件（斜角、标题栏、按钮、控件）也不含几何逻辑——几何在 `Paint` 里，颜色在 `Theme` 里。

**所以最难的那部分工作（拟物化本身）是后端无关的**，它已经写好了。剩下的只是类型替换和一层接口。

**影响**

- 目标走 SDL3 自己的 Android / iOS / 鸿蒙 / Web 后端 → **影响已经很小**，SDL 这一层抽象基本挡住了。
- 目标是自绘（Metal / Vulkan / 原生 Canvas / WebGL）→ 要改的是 15 处碰 `SDL_Renderer` 的调用点、约 258 处类型提及，和一个 `Host` 接口。绘制逻辑一行不用动。

**判断要不要做的依据**：SDL3 官方支持 Windows、macOS、Linux、Android、iOS，鸿蒙也有上游移植，`SDL_Renderer` 在这些平台上都有对应驱动（Win32/D3D、Metal、OpenGL、OpenGL ES、WebGL）。**`model-clever-nebula.md` 里的目标平台全在覆盖范围内，所以这层抽象不是移植的必要条件，只是保险。** 只有当你想用非 SDL 的渲染路径（原生 Metal 深度调优、WebGPU、自定义合成器）时才需要。

**优先级理由**：从「拖得越久越贵」降级为「有具体的非 SDL 目标时再做」。它应该排在 A 线（平台层）和 C 线（Android / 鸿蒙工程）后面。

---

### P1 — `platform/desktop/host_time_sdl.cpp` 在 Windows/MSVC 上编译不过 ✅ 已修

**原现象**

`src/platform/desktop/host_time_sdl.cpp:13` 使用了 `clock_gettime(CLOCK_MONOTONIC, &ts)`。这是 POSIX API，MSVC 不提供（MinGW-w64 新版有）。

而这个文件按设计应该是三平台共用的：

- `src/platform/desktop/sdl_host.hpp:15-16` 注释明写 "Windows, macOS and Linux share this file"；
- `CMakeLists.txt:70` 无条件把它编进 `harker_platform`，没有任何平台判断。

**影响**

Windows/MSVC 构建在编译阶段直接失败，不是运行期问题。

**已做的修改**（提交 `60bd937`）

把「host 域」和「平台原生时钟」显式拆开：

| 符号 | 含义 | 实现 |
| --- | --- | --- |
| `host_now_ns()` | SDL tick 域，所有平台统一 | `SDL_GetTicksNS()`，`src/platform/host_time.cpp` |
| `native_now_ns()` | 平台自己的单调时钟 | 每个平台一份：`src/platform/{posix,windows,macos}/host_time_*.cpp` |
| `host_from_native_clock()` | 两个域之间的换算 | `src/platform/host_time.cpp` |

`host_now_ns()` 保持是 SDL 的 tick 域——输入事件时间戳是 SDL 给的，必须同域，这个不能改。

CMake 侧新增 `harker_add_host_clock(target)`（`cmake/Dependencies.cmake`），按平台选源文件：

| 平台 | 原生时钟 | 文件 |
| --- | --- | --- |
| Windows | `QueryPerformanceCounter` | `src/platform/windows/host_time_windows.cpp` |
| macOS | `mach_absolute_time` | `src/platform/macos/host_time_macos.cpp` |
| 其余（POSIX） | `clock_gettime(CLOCK_MONOTONIC)` | `src/platform/posix/host_time_posix.cpp` |

`src/platform/desktop/host_time_sdl.cpp` 已删除。现在通用层（`host_time.cpp` 和 `desktop/`）里没有任何 OS 头，POSIX 调用只出现在 `platform/posix/` 和 `platform/linux/` 里。

**顺带的收获**：`native_now_ns()` 给了 WASAPI 和 Core Audio 一个现成的时钟来源——`IAudioClock` 数的就是性能计数器，Core Audio 的 host time 数的就是 `mach_absolute_time`。加这两个后端时不用再想时钟域的问题。

**写 Windows 时踩的坑**：`counter * 1'000'000'000 / frequency` 在 int64 里会溢出，QPC 典型频率 10 MHz，机器开机 **22 分钟后**就不对了。改成整秒和余数分开换算。macOS 那边同样分开算（朴素写法要开机 97 年才溢出，但一起改掉更稳）。

---

### P2 — Android 的触摸发生时间在 SDL 里被补掉了

**现象**

代码结构是对的：`src/platform/desktop/sdl_host.cpp:197` 用 `e.tfinger.timestamp` 填 `event_ns`，而 `InputEvent`（`src/platform/input.hpp:19-20`）把「事件发生时间」和「本进程读到的时间」分成了两个字段。这正是原始设计文档要求的「保留事件发生时间与游戏收到时间」。

但 SDL 3.4.22 的 Android 后端不传原始时间。核对 SDL 3.4.22 源码：

```c
// src/video/android/SDL_androidtouch.c:90
SDL_SendTouch(0, touchDeviceId, fingerId, window, SDL_EVENT_FINGER_DOWN, x, y, p);
//                                  ↑ timestamp 传的是 0
```

```c
// src/events/SDL_events.c:1835-1837
if (!event->common.timestamp) {
    event->common.timestamp = SDL_GetTicksNS();
}
```

**结果：Android 上 `e.tfinger.timestamp` 等于「事件进入 SDL 队列的时刻」，不是 `MotionEvent.getEventTime()`。** 事件若已在系统队列里等了一帧，60 Hz 下就可能多算约 16.7 ms，而这 16.7 ms 直接进判定。

（鸿蒙的 SDL 端口会转发 `event.timeStamp`，所以这条只影响 Android。键鼠事件 SDL 给的时间戳是准的，不受影响。）

**影响**

这是判定精度问题，不是编译问题，而且不会在桌面上暴露。Android 是主要目标平台之一，这条必须解决。

**建议**

Android 需要自己的输入桥：把 MotionEvent 的原始时间、触点 ID 和按下／抬起／取消一路传到 `InputEvent`。`InputEvent` 的结构已经就位（`event_ns` / `recv_ns` / `Source::Touch`），缺的只是一个不经 SDL 丢时间的输入源。可以给 `SdlHost` 加一个可选的「原生输入桥」扩展点，而不是在 SDL 层打补丁。

---

### P3 — 鸿蒙需要 SDL main，不是 3.4.22 ✅ 机制已做，提交由接手方填

**原现象**

`cmake/Dependencies.cmake` 用 URL + SHA256 硬锁了 SDL 3.4.22 的 tarball。

而鸿蒙移植已合入 SDL 上游 `main`，3.4.22 里没有。核对本地 3.4.22 源码，`src/video/` 下的视频后端是 android、cocoa、directx、emscripten、uikit、wayland、x11、kmsdrm…… **没有 `openharmony`**。

**影响**

鸿蒙手机上构建不出来。这是硬阻塞，跟渲染层抽象无关——它先一步挡在前面。

tarball + SHA256 的锁法也没法表达「用某个 upstream 提交」。

**已做的部分**（提交 `95c6a65`）

`cmake/Dependencies.cmake` 加了一个选项：

```
cmake -S . -B build -DHARKER_SDL3_GIT_TAG=<commit>
```

填了就从 git 拉 SDL（`GIT_REPOSITORY` + `GIT_TAG`），不填仍然走 3.4.22 的 tarball。桌面和 Android 继续用锁定的版本，构建照样可复现；只有鸿蒙需要指定提交。

**这颗提交由谁定**：用户 2026-12-08 拍板——「鸿蒙不是我负责的，你只要让它足够好改就行了」。所以**这个项目不预设锁哪个提交**，由接鸿蒙平台的人自己填。机制已经齐备，接手方不需要改任何代码。

**其余注意事项**

- SDL 的鸿蒙端口目前按单窗口、单显示器实现；HAP 模板里已列 `2in1`，鸿蒙 PC 复用同一个 HAP 工程。
- 上游文档记录的实机是 Mate 80，桌面交互和手感仍要在对应机型上验证。

---

### P4 — 每次调用都重新测时钟偏移 ✅ 已修

**现象**

`src/platform/desktop/host_time_sdl.cpp:30-33`（已删）每次调用 `host_from_clock_monotonic()` 都重新测一遍 SDL ↔ `CLOCK_MONOTONIC` 的偏移量（两次 `clock_gettime` + 一次 `SDL_GetTicksNS`）。

调用点：`src/platform/linux/audio_alsa.cpp:114`，在**音频线程**上，每渲染周期调一次。

**影响**

额外开销是真的，但"抖动源"这个说法**说重了**。实测（`clock_probe --backend null --seconds 2`，各跑三次）：

| | mean | rms | max |
| --- | --- | --- | --- |
| 改动前 | 0.1 / 0.3 / 0.2 µs | 0.2 / 0.8 / 0.2 µs | 1.3 / 10.3 / 0.8 µs |
| 改动后 | 0.2 / 0.4 / 0.2 µs | 0.2 / 1.7 / 0.3 µs | 0.9 / 23.3 / 0.9 µs |

两个分布完全重叠，看不出差别。旧代码每次重测的精度本来就在 0.2 µs 左右，比 1 ms 的判定窗口小五个数量级。

**已做的修改**（提交 `60bd937`）

偏移量改成测一次并缓存，每 10 秒重测一次（跟踪 NTP 调频）。热路径从三次时钟读降到一次时钟读加两次原子读。

缓存的收益是**少读两次时钟**，以及平台抽象变得自洽，**不是精度**。

**顺带修的**：过期时间戳的判定从「和原生时钟比」改成「和 host 域比」，换算只需要一次原子读，热路径不用再读原生时钟。

---

### P5 — Web / 移动端的硬伤

这些不是设计错误，是移植工作量本身，但值得提前知道。

| 问题 | 位置 | 说明 |
| --- | --- | --- |
| 音频跑在独立 `std::thread` | `src/platform/linux/audio_alsa.cpp:60`、`audio_pipewire.cpp:39`、`null/audio_null.cpp:24` | WASM 不开 pthreads 就没有 `std::thread`，需要 COOP/COEP 头 + Emscripten pthreads |
| 资源按文件系统路径加载 | `src/app/resources.cpp`（`SDL_GetBasePath` + `std::filesystem`） | Web 是虚拟文件系统；Android 资源在 APK 里不是文件路径。两处都要重做 |
| 配置文件用相对路径 | `src/app/config.hpp:68` — `kConfigPath = "harker.conf"` | 移动端 cwd 通常只读，需要改走平台的应用私有目录 |
| 音乐解码只支持 WAV | `src/platform/audio_decode.cpp` — `SDL_LoadWAV` | SDL3 核心**只有 WAV 解码器**。`include/SDL3/SDL_audio.h` 里写明「One can provide their own decompression through an MP3, etc, decoder, but SDL does not provide this directly」。FLAC/OGG/MP3 要另找解码库 |

---

### P6 — 音频解码放在 `app/` 层 ✅ 已修

**原现象**

`src/app/audio_assets.cpp` 直接用 `SDL_LoadWAV` 解码音乐。这是资源/平台层的事，放在 `app/` 会让"换一个解码器"需要改应用层代码。

**已做的修改**（提交 `95c6a65`）

解码挪到 `src/platform/audio_decode.{hpp,cpp}`，接口是一个函数：

```cpp
std::vector<float> decode_audio_file(const std::string& path, int sample_rate, std::string* error);
```

`app/` 只留"音乐文件在哪、和谱面怎么相对定位"（`resolve_audio_path`），解码调 `platform::decode_audio_file`。`src/app/audio_assets.cpp` 现在一个 SDL 符号都没有，`#include <SDL3/SDL.h>` 也去掉了。

放 platform 而不是 core：解码要用 SDL，而 core 必须零 SDL。

---

### P7 — 键名靠"约定"可移植，不是"结构上"可移植

**现象**

`src/platform/keymap.hpp` 的注释说明："The key names are the platform's own ... Another platform has to spell its keys the same way so that one configuration file works everywhere."

实现上分得很干净：`src/platform/keymap.cpp` 是通用的（`keys_for` / `keymap_label`），`src/platform/desktop/keymap_sdl.cpp` 做名字 → `SDL_Scancode` 映射。别名表（`semicolon` → `;`、`esc` → `Escape` 等）和模糊匹配建议也在 `keymap_sdl.cpp` 里。

**评估**

走 SDL 的话完全没问题——SDL 的键名跨平台一致，一份 `harker.conf` 到处能用。只有当某个目标平台不用 SDL 时，才需要重做映射表并保证拼写与 SDL 一致。

**建议**

可接受，不需要现在改。但如果将来做非 SDL 平台，把 SDL 的键名清单作为基准抄过去，别重新设计命名。

---

### P8 — 音频延迟由各后端自行决定，直接影响判定精度

**现象**

| 后端 | 缓冲 | 位置 |
| --- | --- | --- |
| ALSA | 30 ms（`kLatencyUs = 30000`） | `src/platform/linux/audio_alsa.cpp:14` |
| PipeWire | 请求 10 ms，守护进程可能给别的 | `src/platform/linux/audio_pipewire.cpp:46-47` |

**影响**

节奏游戏的判定精度直接跟输出延迟挂钩。新平台（CoreAudio / WASAPI）的默认值都不同，需要逐个调。

**评估**

已有的 `offset_ms` 校准机制（`src/app/app.hpp:52-53`，以及 `harker.conf` 里的 `offset_ms`）是好设计，能吸收一部分差异。这条不是问题，是移植时必须做的一件事。

---

### P9 — 大缓冲后端会让打击音效延迟

**现象**

`src/platform/linux/audio_pipewire.cpp:22-26` 记录了一个已知限制：PipeWire 1.0 给 16 KiB 缓冲，渲染回调要 341 ms 才调一次。歌曲时钟不受影响，但**从游戏线程触发的打击音效要等到下一次回调才混进去，最多晚 341 ms**。

**影响**

节奏游戏的即时反馈主要靠打击音。任何"大缓冲"的后端（CoreAudio 的某些模式、WASAPI 的共享模式）都会有同类问题。

**建议**

移植到新后端时优先选小缓冲模式；如果后端提供 filter/graph 级别的回调（注释里提到的 `pw_filter`），优先用它。

---

### P10 — 时钟邮箱的 seqlock 在弱内存序架构上会读到撕裂样本 ✅ 已修

**原现象**

`src/platform/audio_output.hpp` 的 `ClockMailbox` 写端原来是这样：

```cpp
seq_.store(seq + 1, std::memory_order_release);  // 标"正在写"
frames_.store(sample.frames, std::memory_order_relaxed);
host_ns_.store(sample.host_ns, std::memory_order_relaxed);
rate_.store(sample.rate, std::memory_order_relaxed);
seq_.store(seq + 2, std::memory_order_release);
```

release 存储只保证它**之前**的读写不会后移，保证不了它**之后**的 relaxed 写不会前移。所以 payload 可能在"正在写"这个标记之前就变得可见，读者会看到一个偶数序号配上一份正在被改的 payload。而且三个 payload 写之间也是 relaxed，互相没有顺序，读者可能拿到一半新一半旧。

x86 是 TSO，store 按程序顺序出去，所以这个 bug 在桌面上完全看不出来。ARM 就不同了——安卓、鸿蒙、Linux on ARM 都是弱序架构。

**后果不是小事**：`core/song_clock.cpp:30` 用 `frames` 和 `rate` 一起算播放位置，一份「frames 是这次的、rate 是上次的」的样本会把歌曲时钟挪走。

**已做的修改**（提交 `f66f957`）

全部改成顺序一致（`seq_cst`）。代价是每个操作一道屏障，而一次 publish 是一个音频周期一次、一次 read 是一帧一次，量不出来。

加了一组并发测试：写线程连续 publish 100000 个样本，每个样本的三个字段互相可以校验，读线程检查有没有混进来的。**在 x86 上这个测试改动前后都过**——它把性质写下来了，不是用来复现 bug 的。

---

### P11 — 回放文件不认 CRLF ✅ 已修

**原现象**

`src/core/replay.cpp` 原来这样读方向：

```cpp
r.down = line.substr(c2 + 1) != "0";
```

Windows 上录的文件行尾是 `"0\r"`，于是 `substr` 得到 `"0\r"`，不等于 `"0"`，**每一个抬起都被当成按下**——整份回放全错。`Replay::save` 只写 `\n`，所以只有 Windows 写的文件会中招。

同一行还有 `std::stoll` 不校验整串消耗：`"12abc"` 会被当成 12 通过。

**已做的修改**（提交 `f66f957`）

先去掉行尾的 `\r`；数字解析改成整个字段必须都是数字；方向字段只认 `0` 和 `1`。损坏的文件应该报错，不该被猜。

两组新测试都做过红绿验证：先拿旧代码跑，确认新的测试确实失败，再把修复放回去。

---

## 4. 建议的行动顺序

| 顺序 | 事项 | 何时做 | 状态 |
| --- | --- | --- | --- |
| 1 | 修 `host_time_sdl.cpp` 的 POSIX 依赖（P1） | 开始做 Windows 之前。硬阻塞 | ✅ 已修（`60bd937`） |
| 2 | 时钟邮箱的内存序（P10） | 跑 ARM 之前 | ✅ 已修（`f66f957`） |
| 3 | 回放文件的行尾（P11） | 在 Windows 上录回放之前 | ✅ 已修（`f66f957`） |
| 4 | 抽音频解码接口（P6） | 加第二种音频格式之前 | ✅ 已修（`95c6a65`） |
| 5 | 鸿蒙改用 SDL 上游 main（P3） | 开始做鸿蒙之前。硬阻塞 | ✅ 机制已做（`95c6a65`），**提交由接手方填** |
| 6 | Android 触摸时间桥（P2） | 开始做 Android 之前。判定精度问题，桌面上测不出来 | 未做 |
| 7 | 音频延迟校准（P8、P9） | 每接一个新后端时 | 未做 |
| 8 | 抽 `IRenderer`（P0） | **确定了要走非 SDL 渲染路径之后** | 未做（表现层重构已推进大半） |

剩下两条（5、6）都是硬阻塞或不可逆的正确性问题，优先于渲染抽象。

P1 和 P4 是一起做的：把「host 域」和「平台原生时钟」拆开，顺带把偏移缓存和 Windows 编译阻塞一起解决。详见 2.8。

P0 排在最后，因为 `model-clever-nebula.md` 的目标平台全在 SDL3 覆盖范围内，这层抽象是保险不是必需。表现层重构已经把 `SDL_Renderer` 收进 `Paint` 和 `Environment` 两个文件，剩下的是类型替换和一层接口。

拟物化、菜单、3D 这些渲染工作不受这张表影响，可以继续推进。原始设计文档里「用系统记录的触摸发生时刻判定」「打击音预解码、音频回调只混音」「后端定期取得播放位置及其对应的单调时刻」这三条要求，代码里已经都实现了（见 2.7），不需要返工。

---

## 5. 附录：本文结论的验证方式

```bash
# core 层零平台泄漏
grep -rn "SDL\|unistd\|sys/\|windows.h" src/core/     # 无输出

# 通用层一个系统头都不碰
grep -rln "include <time.h>\|include <unistd.h>\|include <sys/\|include <windows.h>\|include <mach/\|include <alsa/\|include <pipewire/" src/platform/

# app 层 SDL 符号全貌（类型名 vs 真正的调用）
grep -rho "SDL_[A-Za-z_]*" src/app/ | sort | uniq -c | sort -rn

# 碰 SDL_Renderer 的调用点：绘制 + 渲染器状态，按出现次数计
# 收进 paint.cpp 和 environment.cpp 之后是 15（3346454 是 45）
grep -rhoE "SDL_[A-Za-z]*Render[A-Za-z]*\(" src/app/ | wc -l

# 分开数：绘制动作 vs 渲染器状态
grep -rhoE "SDL_Render[A-Za-z]*\(" src/app/ | wc -l        # 绘制调用
grep -rhoE "SDL_SetRender[A-Za-z]*\(" src/app/ | wc -l    # 状态设置

# 纹理状态单独算（不在上面那个数里）
grep -rhoE "SDL_SetTexture[A-Za-z]*\(|SDL_UpdateTexture\(" src/app/ | wc -l

# 哪些文件碰 SDL_Renderer
grep -rl "SDL_Renderer" src/app/

# 每个文件实际调了哪些 SDL 函数
for f in src/app/*.cpp; do echo "== $f"; grep -oh "SDL_[A-Za-z_]*(" $f | sort | uniq -c | sort -rn; done

# 分层行数（跑一下就知道现在的数。精确值记在 docs/portability.md 的「各层规模一览」）
cat src/core/*.cpp src/core/*.hpp | wc -l
cat src/platform/*.cpp src/platform/*.hpp src/platform/*/*.cpp src/platform/*/*.hpp | wc -l
cat src/app/*.cpp src/app/*.hpp | wc -l

# SDL 时钟用的哪个时钟（SDL 3.4.22 源码）
grep -n "CLOCK_MONOTONIC_RAW" <SDL3源码>/src/timer/unix/SDL_systimer.c
```

代码会继续变，上面的行号会漂。判断的依据是文件、符号名和结构，不是行号。
