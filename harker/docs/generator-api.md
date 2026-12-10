# 制谱接口：音频 → 谱面

本文是**契约**：游戏这一侧给制谱器什么、制谱器交回什么、配置和构建在哪里留位子。
模型还没接进来，所以这里只定接缝，不定实现。

事实基准：2026-12-08 并入 main 的 `57ca9f2`（表现层重构和音频解码挪层都在里面）。
本文引用的行号都对着它。

## 1. 一句话

**制谱器只负责把一个音频文件变成一份 osu!mania 文本；文本落盘成 `.osu`；游戏只打文件。**

游戏永远只打一个具体存在的谱面文件。由此白拿的东西：回放和录制照旧有效；
没编 AI 的机器（`HARKER_ENABLE_AI=OFF`）也能玩；谱面能单独分享和检查；
「同一份输入逐音符一致」这条硬指标不受制谱器影响（见第 9 节）。

## 2. 位子在哪

```
src/core/       判定核心。不改
src/platform/   平台层。不改
src/generator/  新增。制谱接口：只用 C++ 标准库，不依赖 core、不依赖 SDL
src/app/        组装：选谱面来源、调制谱器、校验结果
```

依赖方向只有 `app → generator` 和 `app → core`。`generator` 谁都不依赖，
所以它能进 `HARKER_BUILD_GAME=OFF` 的构建（不开窗口就能批量生成、校验）。

`src/generator/` 和 CMake 里的 `HARKER_ENABLE_AI` 是 `model-clever-nebula.md` 已经定下的名字，本文沿用。

## 3. 契约

`src/generator/generator.hpp` 的草稿：

```cpp
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace harker::generator {

// What the game asks for.
struct Request {
  std::string audio_path;  // a real file path on this machine; see section 5
  int lanes = 4;           // the game always plays four
  double difficulty = 0.0; // target star rating; 0: no target
  std::uint64_t seed = 0;  // 0: the model picks; a model may ignore it
};

// How a call is watched. Both parts are optional.
struct Watch {
  // Called on the generating thread; `fraction` is between 0.0 and 1.0.
  std::function<void(double fraction, const std::string& stage)> progress;
  // Set to true to ask the call to give up; generate() then returns false.
  const std::atomic<bool>* cancel = nullptr;
};

struct Result {
  std::string osu;         // the text of an osu!mania beatmap; see section 4
  std::string audio_path;  // the audio the game should play, when it is not the request's; see section 10
  std::string osz_path;    // an osu! package the backend wrote, with the chart and the audio in it; see section 10
  std::string error;       // why there is no usable `osu`
};

class ChartGenerator {
 public:
  virtual ~ChartGenerator() = default;
  virtual const char* name() const = 0;

  // Changes whenever the same request would get a different answer
  // (model version, weights, decoding parameters). Part of the cache key.
  virtual std::string fingerprint() const = 0;

  // Blocks until there is an answer. Runs on the caller's thread, which is
  // never the audio thread. Returns false and fills `result->error` on failure.
  virtual bool generate(const Request& request, const Watch& watch, Result* result) = 0;
};

// What [generator] in the configuration file says. Filled in by the app.
struct Settings {
  std::string backend = "auto";
  double difficulty = 0.0;
  std::uint64_t seed = 0;
  int timeout_s = 600;
  std::string model;     // what a backend does with the four below is its own business
  std::string endpoint;
  std::string command;   // the program to run, without arguments
  std::string cache_dir;
};

// The generators this build has, in the order "auto" tries them.
std::vector<std::string> available_generators();

// `backend` is one of those names, "auto" or "off". Returns nullptr and sets
// `error` when this build has none.
std::unique_ptr<ChartGenerator> make_generator(const Settings& settings, std::string* error);

}  // namespace harker::generator
```

要点：

- **`Request` 只带路径，不带解码后的 PCM。** 这是两个概念：游戏解码是为了播放
  （`platform::decode_audio_file()`，只解 WAV、降成单声道、重采样到 48 kHz）；
  制谱器自己决定怎么读那个文件（它的模型可能只要 22.05 kHz）。需要原始字节、立体声或原生采样率的模型，直接读路径。
- **`Result` 带文本。** 不传 `Chart`、不传音符数组：见第 4 节。
  `audio_path` 只在制谱器替游戏换了一份能播的音频时才填（第 10 节第 5 条）。
- **`generate()` 是阻塞的，线程由调用方决定。** 绝不从音频回调里调。
  窗口里的流程（工作线程 + 进度浮窗）见第 11 节的阶段 3。
- **`Watch` 是可选的。** 模型方不支持进度或取消，忽略它就行。
- **`fingerprint()` 是缓存正确性的关键。** 换了权重或解码参数它必须变，否则旧缓存会被当成新谱。
- **这个头文件只有声明和纯数据结构。** `harker_config_tests` 那个目标直接编译 `config.cpp`，
  不链接制谱器的实现，所以 `app/config.hpp` 可以直接 `#include "generator/generator.hpp"` 来放一个 `generator::Settings`。

## 4. 为什么交回来的是 osu!mania 文本

`src/core/chart.cpp` 的 `parse_osu()` 已经能把 osu!mania 文本变成 `Chart`，有测试
（`tests/core_tests.cpp` 的 `test_parse_osu` 等）。让制谱器交文本：

- core 一行不改，生成结果和手写谱面走同一条路：`parse_osu → select_columns → Session`。
- 缓存、分享、回放都免费：生成物就是一个 `.osu`，`--chart` 直接能打（音频放在它旁边，或者带 `--audio`）。
- 模型方可以脱离游戏单独验证：把输出交给校验器（第 8 节的 `chart_gen --check`）。
- 后端适配层里「音符数组 → osu 文本」只有几十行，模型方照着参考实现写。

模型方要满足的格式约定（对着 `parse_osu` 核过）：

| 项 | 要求 | 不满足会怎样 |
| --- | --- | --- |
| `Mode: 3` | 必须有 | 有 `Mode` 且不是 3 会报错；没有 `Mode` 行则被当成合法谱面 |
| `Difficulty` 的 `CircleSize: 4` | 必须是 4 | 写成 7 会被 `select_columns` 挑列映射到 4 轨，没被挑中的列上的音符就丢了（启动时只打印丢了多少个）；校验器直接拒掉（第 6 节） |
| `HitObjects` 的 x | 四列用 64 / 192 / 320 / 448 | 列号 = `x * 4 / 512`，落在哪个 128 宽的桶里就是哪一轨 |
| 时间 | 整数毫秒，不能为负 | 非整数报错；精度 1 ms（判定窗口 ±25 ms，够用） |
| 长按 | type 带 128，第 6 个字段 `end:hitSound` | 没有结束时间报错 |
| `AudioFilename` | 音频的**文件名**，不带目录 | 游戏就是按它找音乐的（`resolve_audio_path`）；写别的，这份 `.osu` 单独拿去 `--chart` 打会找不到音频 |
| 时间零点 | 音频文件开头 | 游戏从解码出的第一个采样开始播；模型若裁了开头静音，谱面整体错位 |

接口默认用 `.osu` 文本；后端若交回 `.osz` 包，把它的路径填进 `Result::osz_path`，游戏从包里取谱面和音频（2026-12-09 起，见第 10 节）。

## 5. App 里接在哪

现在 `App::init` 里是这一句（`src/app/app.cpp:72`）：

```cpp
loaded = options_.chart_path.empty() ? make_demo_chart() : load_osu(options_.chart_path);
```

它把「谱面从哪来」和「音乐从哪来」绑在了一起：谱面是输入，音频从谱面的 `AudioFilename` 推出来。
项目目标把这两者反过来：**音频是输入，谱面是派生。**

所以加一个新的 `src/app/chart_source.{hpp,cpp}`（在 app 层，不在 core），只做三件事：

1. **选来源**：`--chart` → 读文件；`--audio` → 先看缓存，没有再调制谱器；都没有 → 内置演示谱。
2. **校验生成结果**（第 6 节），再走 `select_columns`。
3. **定音频**：命令行给的 `--audio` 优先；否则按谱面的 `AudioFilename` 相对谱面文件解析
   （`resolve_audio_path`，在 `src/app/audio_assets.hpp:23`；**解码**在平台层的 `platform::decode_audio_file()`，路径解析留在 app）。
   缓存目录里的那份不在音频旁边，所以从缓存读进来时在**内存里**把 `audio_file` 换成真实路径；磁盘上的文件不动。
   这个路径必须是**绝对路径**：`resolve_audio_path` 会把相对名字拼到谱面文件所在目录后面，也就是缓存目录，
   症状是谱面加载了但没声音。命令行的 `--audio` 同理，先 `std::filesystem::absolute` 再用。

`chart_source` 从一开始就把**谱面和音频路径当成一对返回**，不要拆成两个函数：
「选来源」和「定音频」是耦合的（`--chart` 走谱面里的 `AudioFilename`，`--audio` 走命令行的），优先级规则写两遍容易写歪。

谱面文件里的 `AudioFilename` 是音频的文件名（第 4 节），所以谱面和音频放在同一目录时能一起搬走，
换台机器也找得到。`--generate-only OUT.osu` 的输出若不和音频同目录，之后要靠 `--audio` 指定音频。

`App::Options` 加 `audio_path`、`difficulty`、`generate_only`；`main.cpp` 加
`--audio FILE`、`--difficulty N`、`--generate-only OUT.osu`。
`app.cpp` 要改的是三处：谱面来源、音频路径解析、解码这一段（现在它们是紧挨着的一整块）。

**路径约定**：`Request::audio_path` 必须是文件系统上的真实路径。安卓/鸿蒙上 APK/HAP 里的条目不是路径
（和素材目录 `Resources::dir()` 是同一个坑），调用方负责先把音频放到应用能读到的地方。

## 6. 生成结果是「不可信的输入」

和网上下载的 `.osu` 同等对待。进游戏前在 app 层过一遍，任何一条不过就**报错说清楚**，不要静默修正：

- `parse_osu` 通过。它遇到坏行（`Mode` 不是 3、时间不是整数、长按没有结束时间）会抛带行号的
  `std::runtime_error`：catch 住、报出行号。后面几条检查都在它通过之后才跑得到。
- `AudioFilename` 等于音频的文件名。
- 恰好 4 列。这是策略选择，不是技术上不得不：别的列数游戏本来也能接
  （`select_columns` 把 7K 挑列映射到 4 轨、2K 填左边几列），但制谱器只该产 4 键谱，这里宁可报错也不要替它猜。
- 至少一个音符。
- 没有负时间。
- 同一轨上两个音符不能离得太近：判定对每条轨只有一个游标，一次按下只结算游标指向的那个音符，
  挤在后面的音符按不到。阈值是手感问题，由人定；阶段 1 取 25 ms（Perfect 窗口的宽度，
  `chart_source.cpp` 的 `kMinLaneGap`），按在同一个长按里的音符也算。
- 最后一个音符不晚于音频长度，留 100 ms 余量（`kAudioEndSlack`，毫秒取整的误差）。超出的部分不会卡死
  （混音器在音乐放完后输出静音，流继续走），但会在无声里打；给个明确错误比让玩家猜好。

校验只读不改：生成的文本原样落盘。

## 7. 配置位子

`harker.conf` 加一节：

```
[generator]
backend auto            # off | auto | <名字>。auto = 这个构建里有的第一个
difficulty 5.5          # 目标星数；0 = 不限
seed 0
timeout_s 600
model /path/to/weights  # 下面四个怎么用由具体后端决定
endpoint http://127.0.0.1:8000
command /path/to/venv/bin/python
cache_dir .harker/charts
```

要守现有 `config.cpp` 的几条：

- 未知小节、未知设置都是**错误**（`Config::load` 抛异常）。好处是拼错会当场报出来；
  代价是旧配置里不能预先写这一节——现在也没有。
- `Config::save` 必须把这一节写回去，保证 `load(save(c)) == c`
  （`tests/config_tests.cpp` 的 round-trip 测试要加用例）。
- 值按空白切开，**不能含空格**。路径带空格要么不支持，要么读这一节时改成
  「第一个词是键、其余整行是值」——实现时定。
- **密钥不进配置文件。** 接口要鉴权就走环境变量（比如 `HARKER_GENERATOR_TOKEN`），由后端自己读；
  `Config` 里不存，`save()` 就不会把它写到磁盘上。

## 8. 构建位子

现在 `CMakeLists.txt:16-18` 是 `FATAL_ERROR`。改成：

```cmake
add_library(harker_generator STATIC src/generator/generator.cpp)
target_include_directories(harker_generator PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(harker_generator PRIVATE harker_options)

if(HARKER_ENABLE_AI)
  include(GeneratorBackends)                      # cmake/GeneratorBackends.cmake
  harker_add_generator_backends(harker_generator)
endif()
```

- `HARKER_ENABLE_AI=OFF`（默认）：只编注册表和一个「这个构建没有制谱器」的回答，**零新依赖**。
- `=ON`：`harker_add_generator_backends()` 按 `harker_add_audio_backends()` 的写法，
  找到依赖就 `target_sources()` + 定义 `HARKER_GENERATOR_XXX` + 链接。模型方的依赖只出现在这一个函数里。
- 单独一个 `cmake/GeneratorBackends.cmake`，不塞进 `Dependencies.cmake`：后者一 `include` 就会去找 SDL，
  会拖累 `HARKER_BUILD_GAME=OFF` 的构建。
- `harker_generator` 不链接 `harker_platform`（那会拖进 SDL3），也不链接 `harker_core`。
  副作用是模型方在这个目标里**碰不到 core 的类型**（没有 `Chart`、没有 `SongTime`），不要去 include core 的头。

注册方式照 `src/platform/audio_backends.hpp` + `audio_output.cpp`：`generator_backends.hpp` 里
`#if defined(HARKER_GENERATOR_XXX)` 包着工厂声明，`generator.cpp` 里一张表。后端源文件放 `src/generator/backends/`。
**模型方加一个后端 = 一个源文件 + `GeneratorBackends.cmake` 一个分支 + 表里一行；
`src/core`、`src/app`、其余 CMake 一行不改。**

不开窗口的工具 `tools/chart_gen`（链 `harker_core` + `harker_generator` + `config.cpp` + `platform/keymap.cpp`，
和 `harker_config_tests` 的链接行一样；不需要 SDL）：

```
chart_gen --audio song.wav --out song.osu [--difficulty N] [--keymap harker.conf]
chart_gen --check song.osu --audio song.wav     # 校验 + 打印统计：音符数、长按数、每秒音符数、是否超出音频
```

它给模型方批量跑，也给游戏这一侧做回归。

它不链 SDL，所以**不能校验键位**：`validate_keymap` 只有 `platform/desktop/keymap_sdl.cpp` 里那一个实现，依赖 SDL。
`--keymap harker.conf` 在这个工具里只读不验；要验就得链 SDL，和「不开窗口的构建」这个目的冲突。

## 9. 判定确定性怎么算

硬指标「同一份输入在任何机器上逐音符一致」说的是 **(谱面文本, 输入流) → 判级**。
制谱器在保证之外：两次生成、或者两台设备，可能给出不同的谱（采样、浮点、模型版本）。
这没关系，只要：

- 生成结果落盘，**缓存的谱是唯一权威**，一局用的永远是某个具体文件；
- 缓存键包含音频内容、参数和 `fingerprint()`；换了模型不会命中旧谱；
- 启动时打印用的是哪个谱面文件（建议连内容哈希一起打），回放只对同一个文件有意义。

## 10. 对接 Mapperatorinator

同伴用的是 `Huanuyn1/Mapperatorinator`（上游 `OliBomby/Mapperatorinator` 的 fork）。
下面是对着 2026-12-08 的 `d31a634` 核过的事实，以及它们落到契约上的方式。

**它现在是什么**：一个 Python 命令行工具（Hydra + PyTorch；README 要求 ffmpeg 和 CUDA，没有 CUDA 时退回 CPU）。
仓库里没有对外的 HTTP API：`use_server` 是本机多进程 IPC，`web-ui.py` 是本机界面。
所以它现在只能当**子进程**用：桌面端可以，移动端不行。

**输出**：

- 默认写一个 `.osu` 文本文件——`export_osz` 默认是 `false`（`config.py:51`、`configs/inference/default.yaml`）。
  文件放在 `--output_path` **目录**里，名字是 `beatmap<uuid>.osu`（`inference.py:572`）。
- `export_osz=true` 时打一个 `.osz`：`zipfile.ZipFile(path, 'w')` 用默认的 `ZIP_STORED`（不压缩），
  里面一个 `.osu`、按原文件名放进去的音频、可选的背景图（`postprocessor.py:541-550`）。

**和契约对上的地方**（都不用改）：

| 契约要求 | 仓库实际 |
| --- | --- |
| `Mode: 3`、`CircleSize: 4` | `gamemode=3`、`keycount=4`；`CircleSize` 取 `keycount`，没给时取 4（`inference.py:396`） |
| 四列 x 用 64 / 192 / 320 / 448 | `x = int((列 + 0.5) * 512 / 键数)`（`processor.py:1373`） |
| 整数毫秒 | `int(round(time))`（`postprocessor.py:225`） |
| 长按第 6 个字段 `end:...` | `x,192,time,128,hitsound,end:...`（`postprocessor.py:253`） |
| `AudioFilename` 是音频的文件名 | `Path(args.audio_path).name`（`inference.py:394`） |
| 时间零点是文件开头 | `start_time` / `end_time` 不给时整首都生成 |

**要改、要定的**：

1. **难度是浮点星数**（1.0–10.0，`config.py:26`），不是整数。`Request::difficulty` 和 `Settings::difficulty` 是 `double`；0 表示不限。
2. **输出格式两种都收。** 2026-12-08 拍板用默认的 `.osu`；2026-12-09 用户说模型传回的是 `.osz`，
   于是 `Result` 加了 `osz_path`：后端开了 `export_osz` 就把那个包的文件路径填进去，`osu` 可以留空；
   不开就照旧填 `osu` 文本。读包在 App 这一侧（`src/platform/zip_reader.*`，存储和 DEFLATE 两种条目都读，
   不依赖 generator 层，也不引库）。按名字挑 `.osu` 条目和 `.wav` 条目，不取归档里的第一个文件。
   游戏只会解 WAV：包里的音频不是 WAV 时报错。
3. **结果是「目录里一个 uuid 文件」。** 后端把 `--output_path` 指到一个新建的空临时目录，进程退出后目录里应该正好一个
   `.osu` 或 `.osz`；不要去解析 stdout 里的 `Generated beatmap saved to ...`，日志格式会变。
4. **起进程是平台层的事，后端在 generator 层。** `ChartGenerator` 这个接口本身和机制无关（音频路径加参数 → 谱面文本，
   带进度和取消），桌面和手机共用它；子进程只是其中一种后端。

   - 进程原语放 platform：`src/platform/process.hpp`，`posix/` 和 `windows/` 各一个源文件，负责起进程、读 stdout、结束进程。
     做成不依赖 SDL 的小库 `harker_process`，生成器和游戏都用它。
   - Mapperatorinator 后端放 generator 层（`src/generator/backends/mapperatorinator.{hpp,cpp}`）：拼 argv、把输出里的进度条解析成进度、取消或超时时结束进程。
     2026-12-09 写好并测过（用一个扮演模型的脚本）。配置：`[generator] command`（解释器或包装脚本，默认 `python`）、
     `script`（`inference.py` 的路径）、`model`（模型权重）、`lora`（LoRA 权重，可空）、`timeout_s`。`backend auto` 在 `model` 配了之后会选它。
   - 以后手机上的进程内后端实现同一个接口，完全不碰进程。
   - **Python 的 stdout 接管道时是块缓冲的**，`print()` 不会一行行出来。起进程时设 `PYTHONUNBUFFERED=1`（或给 argv 加 `-u`），
     否则进度会攒到几 KB 才出现，甚至进程退出才一次性出来。
5. **音频格式：服务侧转 WAV**（2026-12-08 拍板）。它收 `.mp3` / `.wav` / `.ogg` / `.m4a` / `.flac`（`inference.py:198`），
   游戏只会解 WAV，所以非 WAV 的音频由服务那一侧转一份 WAV 给游戏播（它本来就依赖 ffmpeg）。契约上：

   - 原文件是 WAV 时不用转，`Result::audio_path` 留空。
   - 转了就把 WAV 的路径填进 `Result::audio_path`。游戏在生成结束后解码它（留空则解码原文件），解不出来就报错。
   - **游戏不在生成前要求原文件能解**——否则 mp3 永远进不来。
   - **顺序：先转 WAV，再让模型听这份 WAV，交回给游戏的也是它。** 模型听 mp3、游戏播 ffmpeg 转出来的 WAV，
     两边解码器的起始延迟不一样，谱面会整体偏几十毫秒，正好是判定窗口的量级。
   - 缓存里这份 WAV 和 `.osu` 存在一起，缓存那份 `.osu` 的 `AudioFilename` 写它的文件名。
   - WAV 用单声道、48 kHz、16 位就够——游戏本来就降成单声道 48 kHz。
6. **`fingerprint()`** 至少含：模型权重标识（路径或仓库 revision）、`lora_path`，以及会影响输出的推理参数
   （`temperature`、`cfg_scale`、`top_p`、`super_timing`、`hold_note_ratio`、`resnap_events` 等）。
7. **其余参数先放 `[generator]`，不进 `Request`**：`title` / `artist` / `version`、`bpm` / `offset`、
   `start_time` / `end_time`、`hold_note_ratio`、`scroll_speed_ratio`、`descriptors`、`beatmap_path`（参考谱面）。
8. **seed**：不给就随机（0–65535，`inference.py:160-161`）；`Request::seed == 0` 时不传。
9. **同一个 seed 不保证跨机器一致**（采样加浮点）。缓存规则照第 9 节：落盘的谱才是权威。

## 11. 分阶段

- **阶段 1：位子**（不等模型方，不动表现层）
  `generator.hpp` / `generator.cpp` / `generator_backends.hpp`、`[generator]` 配置、
  `app/chart_source.*`、`--audio` / `--difficulty` / `--generate-only`、`tools/chart_gen`、测试。
  参考实现放一个 `canned` 后端：把配置里指定的一份现成 `.osu` 当作生成结果返回，几十行。
  这一阶段 `--audio` 是同步的：窗口要等生成完才开，进度打在终端。终端里够用，但不是终态。

- **阶段 2：模型方接入**
  一个源文件 + `GeneratorBackends.cmake` 一个分支 + 表里一行。
  Mapperatorinator 的后端是一个桌面端子进程后端：起进程由平台层提供（第 10 节第 4 条）。

- **阶段 3：窗口里的流程**（表现层和平台层的改动已经并入 main）
  现在的 `App::init` 从读配置到开窗口全是同步的，制谱跑几分钟的话会卡在开窗之前、屏幕什么都没有。
  所以顺序要改成：开窗 → 菜单 → 玩家选音频 → 工作线程里生成 → 进度浮窗 → 换掉 `chart_` / `music_` → `start_song()`。
  「正在生成」是一个 `app::Screen` 实现，用 `push_modal` 压在菜单上，
  `Screen::update(now_ns)` 每帧读进度（`App` 里的状态枚举已改名 `GameState`，接口名不再撞车）。
  选文件框走平台层：`SDL_ShowOpenFileDialog` 在 SDL3 核心里（3.2.0 起），要 `SDL_Window*`，
  而窗口只有 `platform::SdlHost` 拿着；它是异步的，回调可能来自另一个线程，结果要经线程安全的渠道交回主循环。
  进度从工作线程传到主线程用原子量或 seqlock。

  这一步要先解掉四个现存的耦合（行号是 `57ca9f2` 的）：

  1. **开窗时的轨道数来自谱面**：`host_options.lanes = chart_.lanes;`（`app.cpp:134`）。
     新流程里开窗时还没有谱面。改成 `kGameLanes`——`select_columns()` 总是把谱面映射到 4 轨，
     所以现在 `chart_.lanes` 恒等于 `kGameLanes`，行为不变。
  2. **音频解码也是同步的**：`platform::decode_audio_file()`（`app.cpp:103`）。一首 3 分钟的 WAV 也要解一会儿。
     解码放进同一个工作线程，生成完接着解出 PCM；主线程只在 `start_song()` 之前取结果。
  3. **校验要在换 `chart_` 之前做完**。`start_song()` 按 `chart_.last_time() + 1s` 算 `song_end_`（`app.cpp:422`），
     第 6 节那些错误必须在换掉 `chart_` / `music_` 之前抛出来，否则会拿一个错的谱面去开歌。
  4. **取消之后的模态栈要弹干净**。`start_song()` 和 `return_to_menu()` 都会 `env_.clear_modals()`（`app.cpp:426`、`:454`）；
     取消生成走同一条路，否则「生成中」的浮窗留在栈顶，而最上面的 modal 吃全部输入，菜单会被挡住。

  这一步只多一个状态，不涉及美术方向。

- **阶段 4：移动端**
  移动端不能起子进程，也不能加 HTTP 客户端库（不新增构建依赖），所以手机上的制谱器只能是**进程内库调用**；
  子进程或 HTTP 后端只能桌面端用。验收要量「手机生成一首歌的耗时和峰值内存」；
  权重体积决定手机上放哪个模型。

## 12. 模型方那边：已核实的结论（2026-12-10 交接）

第 10 节已经对着仓库回答了的：接口是命令行子进程；输入是音频文件路径，收 mp3 / wav / ogg / m4a / flac；
输出默认是 `.osu` 文本、可选 `.osz`；时间零点是文件开头；难度是浮点星数；seed 有；进度是 stdout 日志、取消靠结束进程；
失败是抛异常。格式细节（x 坐标、长按字段、`AudioFilename`）也都对得上。

已经拍板的：输出默认 `.osu`，开了 `export_osz` 就交 `.osz`（2026-12-09）；非 WAV 的音频由服务侧转 WAV 给游戏播（第 10 节第 2、5 条）。

2026-12-10 核对 Mapperatorinator 上游仓库（`Huanuyn1/Mapperatorinator`）后的结论：

1. **服务化**：上游**没有 HTTP 服务**。只有两样——`inference.py`（CLI 子进程，桌面端 harker 现有的
   `mapperatorinator` 后端就是这么接的，已经能工作），和 `osuT5/osuT5/inference/server.py` 的
   `InferenceServer` / `InferenceClient`（`multiprocessing.connection` 本机 IPC，Windows 命名管道
   `\\.\pipe\Mapperatorinator`，模型常驻但只能同机，接口是预处理后的模型输入 dict 不是音频路径，
   游戏侧没法直接用）。要跨机器 / 模型常驻，得同伴新写一个 HTTP 服务，上游没有、也不是原始目标的必需项。

2. **权重**：git 仓库（约 520 个文件）里**没有权重文件**。权重在 HuggingFace 的**私有**仓库
   `OliBomby/Mapperatorinator-v32`（`push_to_hub.py` 里 `private=True`）。`model_path` 是本地路径，
   跑 `inference.py` 需要本地权重目录——要么给 token 让它 `from_pretrained` 下载，要么同伴直接给权重
   文件。**这一步没做之前，桌面端子进程后端也跑不出谱。**

3. **不是 ncnn**：`model-clever-nebula.md` 说「设备端制谱小模型用 ncnn」，但 Mapperatorinator 是
   PyTorch（transformers，`Mapperatorinator.from_pretrained`）。移动端要的 ncnn 小模型需要
   PyTorch → ncnn（ONNX → ncnn）转换，仓库里没有 `.onnx` / `.param`，**这一步没做**。移动端在 ncnn
   就绪前只能玩已有谱（`HARKER_ENABLE_AI=OFF`）。

4. **现状**：桌面端子进程后端（`src/generator/backends/mapperatorinator.*`）已接好，卡在「没有本地
   权重」；移动端 ncnn 完全没做；HTTP 服务化上游没有、非必需。

仍待同伴给的：耗时与资源（一首 3 分钟歌在目标硬件的耗时 / 峰值内存）、`fingerprint()` 该拿什么当
版本标识（换模型或 LoRA 时它必须变）。

## 13. 不动的东西

- `src/core/**` 一个字不改。`Chart`、`parse_osu`、`Session` 照旧。
- 判定只发生在 `Session::advance`；生成结果只是又一份谱面。
- `src/platform/**` 的现有内容不改。子进程后端要起进程时，按 `host_time` 的方式加一个新源文件，不动别的。
  呈现层的硬规则不受影响：制谱器不画任何东西。
- 默认构建不新增依赖。
