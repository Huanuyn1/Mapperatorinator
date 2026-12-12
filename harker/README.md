# harker

四键下落式音游的框架。方向见 `model-clever-nebula.md`；这一版只做 Linux x86-64，但把平台边界留好了。

## 目录

```
src/core/        谱面、判定、回放、歌曲时钟、混音。不依赖 SDL，也不依赖任何系统头文件
src/platform/    窗口与输入、各平台原生音频
  desktop/       SDL 窗口、SDL_Renderer、输入事件（Windows / macOS / Linux 共用）
  linux/         PipeWire（用流时钟）、ALSA（回退）
  null/          假设备：没有声卡的机器和自动化测试用
src/app/         呈现层：环境（environment）、主题（theme）、画笔（paint）、资源（resources）、
                 外观层（ui：色块/控件/碎裂/字符网格）、屏幕（menu 启动菜单、game 打歌画面、
                 overlay 暂停结算）
tools/           touch_probe（量输入延迟）、clock_probe（量音频时钟）、chart_gen（制谱/校验）、
                 bake_font_atlas.py、shot/（离屏截图）
tests/           core、config、generator、app、platform 的单元测试
```

加一个平台只需要在 `src/platform/` 下加音频后端，并在 `cmake/Dependencies.cmake` 的
`harker_add_audio_backends()` 里加一个分支；`src/core/` 和 `src/app/` 不用动。

## 构建

需要 CMake ≥ 3.20 和 C++20 编译器。

- **SDL3**：系统里装了就直接用；没装时 CMake 下载 3.4.22 的源码一起构建。
  手上已有源码时用 `-DFETCHCONTENT_SOURCE_DIR_SDL3=/path/to/SDL3-3.4.22`。
- **Linux 音频**：PipeWire 和 ALSA 的开发包。两个都没装时只有 null 后端。
- **SDL3 的 X11 窗口**：需要下面这条命令里的 X11 开发包，其中 `libxi-dev` 负责触摸和笔。
  Ubuntu 24.04 没有 `libsdl3-dev`，所以 SDL3 走源码构建。

```sh
sudo apt install -y libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev \
    libxfixes-dev libxkbcommon-dev libpipewire-0.3-dev libasound2-dev
cmake -S . -B build
cmake --build build -j
ctest --test-dir build
```

可选的包：

- `libxss-dev`：让 SDL 能在游玩时阻止息屏。纯触摸游玩时有用；没装时 CMake 会打印
  `libxss not found` 并关掉这个功能。
- SDL3 每次都从源码构建比较慢。装好 SDL3 之后，配置时会直接用系统里那份。

只构建 `core` 和它的测试，不需要 SDL：

```sh
cmake -S . -B build-core -DHARKER_BUILD_GAME=OFF
cmake --build build-core -j && ctest --test-dir build-core
```

## 运行

```sh
./build/harker                    # 先出启动菜单；选 Play 后打内置演示谱（D F J K、鼠标或触摸）
./build/harker --skip-menu        # 不出菜单，直接开打
./build/harker --chart song.osu   # osu!mania 谱面（只支持 Mode: 3）
./build/harker --audio song.wav   # 播放这个音频；没给 --chart 时，为它生成一份谱面
./build/harker --audio song.wav --generate-only song.osu   # 只生成谱面、写进文件，不开窗口
./build/harker --difficulty 5.5   # 生成的谱面要瞄准的星数（0 到 10），盖过配置文件里的
./build/harker --autoplay         # 机器人按谱打，用来核对整条链路
./build/harker --headless --autoplay --backend null   # 无窗口、无声卡
./build/harker --debug           # 打歌画面上显示开发者信息：音频后端、时钟、每帧绘制调用数
./build/harker --record run.csv   # 把这一局的输入存成文件
./build/harker --replay run.csv   # 回放一份输入
./build/harker --backend alsa     # 指定后端：auto、pipewire、alsa、null
./build/harker --offset-ms 20     # 校准：声音比后端报告的晚多少毫秒
./build/harker --keymap my.conf   # 换一份键位配置（默认读 ./harker.conf）

./build/clock_probe --backend pipewire --seconds 5   # 音频时钟的速率和抖动
./build/touch_probe --seconds 30 --out probe.csv     # 按下、接收、亮屏的时刻

./build/chart_gen --audio song.wav --out song.osu    # 生成一份谱面（不需要 SDL）
./build/chart_gen --check song.osu --audio song.wav  # 按游戏的标准校验一份谱面
```

## 制谱接口

玩家给一个音频文件，游戏为它生成一份谱面。接口在 `src/generator/`：音频路径进，osu!mania 文本出，
生成的谱面落盘成 `.osu`，游戏只打文件。默认构建里没有真正的制谱器，`--audio` 会报「这个构建没有制谱器」。
`harker.conf` 的 `[generator]` 一节说明用哪个后端，也可以用命令行 `--generator NAME` 盖过它。`canned` 是参考后端，
把 `model` 指向的一份现成 `.osu` 原样返回；它不会被自动选中，要用 `[generator] backend canned` 或 `--generator canned` 点名。
契约、校验规则和接入一个后端的步骤见 `docs/generator-api.md`。

## 键位配置

游戏永远只有 4 条**虚拟轨**。物理键绑到虚拟轨上，绑多少个都行：8 个键玩 4 轨，
或者一只手玩 4 轨。把 `harker.conf.example` 复制成 `harker.conf` 就能改。

```
[keys]
d 0
f 1
j 2
k 3
left shift 0      # 同一个键名可以绑到同一轨，也可以绑到别的轨
```

键名不区分大小写，用 SDL 的名字（`D`、`Space`、`Left Shift`、`Up`、`1`）。
标点键 SDL 用符号命名，也接受常见叫法：`semicolon`、`comma`、`period`、`slash`、
`minus`、`equals`、`esc`、`shift`、`ctrl`、`alt`。写错会报出候选名字。

谱面不是 4 列时（比如 7K、2K），游戏会把它映射到 4 条轨上：宽的谱面等距挑 4 列，
窄的谱面占左边几列。用掉的列和丢掉的音符数会在启动时打印出来。也可以在配置里
写死要哪几列：

```
[columns]
0 0
2 1
4 2
6 3
```

这一节只在谱面不是 4 列时才读。

## 几个设计决定

- **判定用整数时间。** 歌曲时间是一串微秒整数，判定结果不经过浮点，同一份输入在任何机器上
  逐音符一致。核心默认窗口是 ±25 / ±50 / ±100 ms，`App` 从配置传入（当前放宽到 ±50 / ±100 / ±200 ms）。
- **输入按事件发生的时间判定，不按这一帧取到它的时间。** 每个输入带着系统给的时间戳，
  用音频时钟换算成歌曲位置，再和音符比较。
- **以音频时钟为准。** 后端定期报告「此刻听众已经听到第几帧、对应哪个时刻」，
  `SongClock` 用这些报告拟合一条线：帧率变化不会让歌曲时间抖动，后端停止报告时歌曲时间冻结。
- **迟到的输入有收件宽限。** 音符过了判定窗口再过 100 ms 才结算漏击，
  所以慢一帧或事件在队列里多待一会儿，不改变判级。
- **回放和实时游玩走同一条路。** `Session` 先按时间顺序应用输入，再结算漏击。
  测试里用 30 / 60 / 120 / 144 / 240 Hz 和人为卡 50 ms 的帧时间回放，逐音符判级相同。
- **音频回调只混音。** 音乐和打击音在开播前就绪，回调里不分配、不加锁。
- **键位和谱面列数是两层。** 游戏只有 4 条虚拟轨，物理键绑上去；谱面的列也映射上来。
  这样判定、判定画面、输入看到的永远是同一套 4 条轨。

## 目前的边界

- 启动菜单的选项写进 `harker.conf`：语言、音量、下落速度、偏移、键位都落盘，
  下一次启动还是这些。选项只改画面和声音，不影响判定。菜单的画法见
  `docs/presentation-api.md`。
- 暂停只能从游戏里按 Esc 进，暂停窗口里可以继续、重来或回主菜单；没有跳转。
  窗口失焦时只释放按住的键。
- 音频只解码 WAV。**导入 `.osz` 时包里是 mp3 的会被转成 WAV**:大多数 osu! 谱面装的都是
  mp3,导入时用外部程序（`ffmpeg`）转一份 WAV、连谱面一起重新打包,所以导入完就能放。
  机器上没有 `ffmpeg` 时导入会失败，并把原因说清楚。用生成器做的谱面不受影响
  （它做的包里本来就是 WAV）。
- 判定窗口和长按规则是写死的默认值，还没有做成可配置。
- 后端报告的位置不含声卡、扬声器、蓝牙本身的延迟，这部分靠 `--offset-ms` 校准。
- 触摸按横坐标把触点分到四条轨道（左右各两轨），手指滑过轨界会换轨，多指同时按就是和弦。
  没有做触屏专用的判定时间戳修正。
- 非 4 列的谱面是「挑列」而不是「重新排键」，被挑掉的音符就丢了。宽谱面等距挑选，
  挑哪几列可以在配置里写死。
- **PipeWire 的回调很稀。** PipeWire 1.0 给 `pw_stream` 的缓冲区是 16 KiB（48 kHz 下每 341 ms
  回调一次）。歌曲时钟不受影响，`clock_probe` 实测速率误差小于 0.1%、抖动不超过 1 ms；但按键
  触发的打击音要等下一次回调才混进去，最多晚 341 ms。改用 `pw_filter`（每个图周期回调一次）
  可以解决，目前没做成：WirePlumber 没有把这样的节点连到输出上。
