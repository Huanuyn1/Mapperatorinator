## Context · 原生跨平台音游选型

**我会选 C++20 + CMake + SDL3，音频和触摸接各平台原生接口，设备端的制谱小模型用 ncnn。** 首版按四键下落式设计。Go、Rust 的性能也足够，我选 C++ 是因为鸿蒙 NDK、Android 的 Oboe、桌面音频 API 和 ncnn 都能直接接进一个工程。谱面、判定、回放和 2D 绘制共用，平台层负责解释「手指什么时候按下」和「这个时刻歌曲播到哪儿」。

### 平台怎么覆盖

| 目标 | 实现与交付 |
| --- | --- |
| Android | SDL3 画轨道和音符，保留 `MotionEvent` 的发生时间和触点 ID，音频用 Oboe，优先请求 AAudio 低延迟回调。交付 APK / AAB。 |
| 鸿蒙手机 | 原生 HarmonyOS 5.0.4 / API 16 起步。ArkTS `UIAbility` 做外壳，`XComponent` 承载 C++ 画面，OHAudio 播放，打包 HAP。 |
| 鸿蒙 PC | 复用同一个 HAP 工程，声明 `2in1`。键盘、触控、窗口缩放后的坐标和失焦时释放长按，分别在鸿蒙电脑上验。 |
| Windows / macOS / Linux | 共用 `SDL_Renderer`。音频分别接 WASAPI 的 `IAudioClock`、Core Audio 的 host time / sample time、PipeWire 的流时钟，Linux 留 ALSA 回退。 |
| Linux ARM / LoongArch64 | 发标准 CMake 源码工程，保留标量 CPU 路径，GPU 加速可选。`RHYTHM_ENABLE_AI=OFF` 时仍可导入、游玩已有谱。ncnn 有 Linux ARM、LoongArch64 和鸿蒙构建流程，Debian sid 已提供 `arm64`、`loong64` 的 SDL3 开发包。[ncnn 构建](https://github.com/Tencent/ncnn/tree/master/.github/workflows) · [Debian 包](https://packages.debian.org/sid/libsdl3-dev) |

**鸿蒙要特别处理 SDL 版本。** 截至 **2026-12-06**，鸿蒙移植已合入 SDL 上游 `main`，当时的稳定版 `3.4.22` 尚未收录。Android 和桌面先用稳定版，鸿蒙锁定含该移植、通过真机测试的提交。上游文档记录的实机是 **Mate 80**，后端目前按单窗口、单显示器实现。模板已列 `2in1`，华为也用它表示 PC/2in1。这个配置给了鸿蒙 PC 原生打包的起点，桌面交互和手感仍要用对应机型验证。[SDL 鸿蒙移植说明](https://github.com/libsdl-org/SDL/blob/a24429c192cfee5ae92697f12f219cad27635fb4/docs/README-harmonyos.md) · [3.4.22 源码](https://github.com/libsdl-org/SDL/tree/release-3.4.22) · [HAP 模板](https://github.com/libsdl-org/SDL/blob/a24429c192cfee5ae92697f12f219cad27635fb4/openharmony-project/entry/src/main/module.json5) · [华为设备类型](https://developer.huawei.com/consumer/cn/doc/harmonyos-guides/module-configuration-file)

### 触控延迟怎么处理

1. **用系统记录的触摸发生时刻判定。** SDL 3.4.22 的 Android 后端调用 `SDL_SendTouch(0, …)`，随后 SDL 用 `SDL_GetTicksNS()` 补时间。如果事件已经在系统队列里等了一帧，60 Hz 下就可能多算约 16.7 ms。因此 Android 输入桥要把原始时间、触点 ID 和按下／抬起／取消一路传给判定。鸿蒙 SDL 端口已经转发 `event.timeStamp`。直接用 ArkUI Native 时，`OH_ArkUI_UIInputEvent_GetEventTime` 可取事件发生时间，单位是纳秒。华为文档给出了单位，触摸时钟和音频时钟的原点、休眠行为仍需真机核对。保留事件发生时间与游戏收到时间，也方便定位手感差在哪一段。[华为触摸时间接口](https://developer.huawei.com/consumer/cn/doc/harmonyos-references/capi-ui-input-event-h#oh_arkui_uiinputevent_geteventtime) · [Android 触摸源码](https://github.com/libsdl-org/SDL/blob/release-3.4.22/src/video/android/SDL_androidtouch.c#L90) · [SDL 补记时间](https://github.com/libsdl-org/SDL/blob/release-3.4.22/src/events/SDL_events.c#L1835) · [鸿蒙触摸源码](https://github.com/libsdl-org/SDL/blob/a24429c192cfee5ae92697f12f219cad27635fb4/src/video/openharmony/SDL_openharmonyevents.c#L434)
2. **用正在播放这首歌的输出流对表。** 后端定期取得播放位置及其对应的单调时刻。判定偏差等于 `按下时的歌曲位置 − 音符目标位置`。假设 48 kHz 的流里还有 960 帧在排队，拿已写帧数算进度，就会把一次准点输入判晚 20 ms。Android 用 AAudio 播放时间戳。鸿蒙用 `OH_AudioRenderer_GetAudioTimestampInfo` 取提交到硬件的帧位置和时间，在支持的设备上按 48 kHz 申请 FAST，API 20 起可用 `OH_AudioRenderer_GetFastStatus` 查实际状态。暂停、跳转、换耳机后重建映射。硬件提交到实际出声还有一段延迟，扬声器、有线、蓝牙按路由分别校准，抖动另外实测。[Android 低延迟指南](https://developer.android.com/games/sdk/oboe/low-latency-audio) · [华为 OHAudio 播放指南](https://developer.huawei.com/consumer/cn/doc/harmonyos-guides/using-ohaudio-for-playback) · [播放时间戳接口](https://developer.huawei.com/consumer/cn/doc/harmonyos-references/capi-native-audiorenderer-h#oh_audiorenderer_getaudiotimestampinfo)
3. **分别量分数和手感。** 输入按发生时间判级，渲染只读歌曲进度。给迟到的输入留一段有上限的收件宽限，再结算漏击。打击音预解码，音频回调只混音。用同一份带时间戳的输入在 60 / 120 / 144 Hz 和人为卡一帧的条件下回放，要求逐音符判级相同。用真机触摸后同时闪屏、播放点击声，高速摄影或外部采集分别测触摸到亮屏、触摸到出声的 P50/P95。扬声器、有线和蓝牙各测一组。目前有上游设备记录，以及接口和源码依据，具体机型的端到端延迟尚待实测。

### Mapperatorinator 的热度与用途

**在 osu! 自动制谱这个细分方向，我会把它当作首个基准。** 2026-12-06 的 GitHub 快照为 **663 个 star、89 个 fork**。最新正式版 **v32.0.0** 发于 **2026-05-23**，`main` 在 **2026-11-13** 还有两次修复。Hugging Face 的 V32 基础模型当时显示**近一个月下载 62,073 次**，也有人公开了基于它训练的 LoRA。这个数统计下载次数，其中可能有重复拉取，活跃玩家数还需要别的数据。[GitHub 统计](https://api.github.com/repos/OliBomby/Mapperatorinator) · [正式版](https://github.com/OliBomby/Mapperatorinator/releases/tag/v32.0.0) · [最近提交](https://github.com/OliBomby/Mapperatorinator/commit/d31a634710945d74eb8efb72d54c0ea85a6d60c2) · [HF 模型](https://huggingface.co/OliBomby/Mapperatorinator-v32) · [第三方 LoRA](https://huggingface.co/tiller4431/Mapperatorinator-v32-LoRA-nebuwua)

**先用桌面模型出好谱，再决定手机上跑多大的模型。** Mapperatorinator 的 `gamemode=3`、`keycount=4` 能生成四键 `.osu`。V32 单个权重约 **866 MB**，工作站生成一次，同一张谱就能拿到各端试打。手机离线出谱另选可转 ncnn 的小模型，先验证拍点、起音、声部活动，再用 C++ 排键。例如同一段副歌，简单谱让一个拇指按住人声长音，另一个点军鼓，困难谱再把句尾鼓花排成双手交替。这个选择既用到了音乐分析，也照顾了触屏双拇指和桌面四指不同的打法。推理放在导入歌曲时，游玩直接读缓存。[Mapperatorinator 推理说明](https://github.com/OliBomby/Mapperatorinator#command-line-inference) · [V32 权重](https://huggingface.co/OliBomby/Mapperatorinator-v32/tree/main) · [ncnn](https://github.com/Tencent/ncnn)

找时间和排键可以分开验证。先用 Beat This! 的逐拍和小节首拍时间戳跟住变速，用鼓、人声等分轨的起音给排键提供候选。已有 Dance Dance Convolution 从音频分两步生成可导入 StepMania 的谱面，先选落脚时刻，再选方向。已发行的《Melody’s Escape》也实现了导入自己的音乐、生成关卡、直接游玩的流程。[Beat This!](https://github.com/CPJKU/beat_this) · [Dance Dance Convolution 论文](https://proceedings.mlr.press/v70/donahue17a.html) · [Melody’s Escape](https://store.steampowered.com/app/270210/Melodys_Escape/)

### 第一个可玩的版本

- 先在 `src/core/` 实现一份四键谱的读取、整数时间判定和回放，`src/platform/` 接原生输入与音频，`tools/touch_probe.cpp` 记录按下、接收、出声和亮屏的测量依据。第一批设备选 Android 手机、鸿蒙手机、鸿蒙 PC 和 Linux 桌面，同一首谱测多指和弦、长按时另一指连点、切耳机和窗口失焦。
- 再用根 `CMakeLists.txt` 和 `src/generator/` 接可选的本地小模型。Windows、macOS、Linux 跑相同回放，`aarch64` 和 `loongarch64` 各做一次干净源码构建。用恒速电子乐、鼓点密的乐队曲和变速现场录音盲打 V32 与本地生成的谱，记录具体跑拍或排键别扭的小节，同时测手机生成一首歌的耗时和峰值内存。
