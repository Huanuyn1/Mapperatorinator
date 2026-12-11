# 按键音效

打歌时的按键声在 `src/app/key_sound.*`（`KeySound`）。它不参与判定：判定只在 `Session::advance` 里发生。
按键声只问一件事——这一下按下去的时候，那条轨上有没有还没判的音符——来决定怎么响。

## 规则

| 情形 | 怎么响 |
| --- | --- |
| 按下，音符在判定窗口内 | 按键音，再叠一层命中层（更亮、更脆） |
| 按下，没有音符 | 只有按键音，音量 55% |
| 同一个键连着按 | 每次音高差 ±7 音分；上一声没响完会被 4 毫秒淡出切断 |
| 四个键 | 各有音高（外侧 ±60 音分）和左右声像 |
| 和弦（相邻两下不超过 15 毫秒） | 第一声全音量，之后每声 70%；整个和弦超过 45 毫秒算新的和弦 |
| 键还按着又来一次按下 | 忽略：那是轴体抖动 |
| 长按完成、松开 | 一声更高更轻的按键音（35%，+300 音分） |
| 长按提前松开 | 无声 |

所有数字都是 `KeySound` 里的 `constexpr`，改那一处即可。混音时总线上有软限幅：0.6 以下原样通过，以上向 1 弯曲，
和弦叠在很响的音乐上也不会硬削波。

## 素材

| 文件 | 用途 | 来源 | 许可 |
| --- | --- | --- | --- |
| `assets/y2k/sounds/key-press.wav` | 按键音 | Holy Panda 单键按下声（tplai/kbsim） | MIT |
| `assets/y2k/sounds/key-hit.wav` | 命中层 | EG Crystal Purple 单键按下声（Mechvibes） | CC BY 4.0 |

两个文件都由 `tools/tune_key_sound.py` 从原始录音处理而来：裁掉起音前的静音（不裁的话按键声会晚几毫秒）、
裁掉尾巴并淡出、去掉 80 Hz 以下的隆隆声、峰值归一到 0.5。许可全文在 `assets/y2k/sounds/LICENSE-key-sounds.txt`。
素材缺失时退回 `make_click()` / `make_tick()` 的合成音。

换音效：换源文件重跑脚本，或直接替换这两个 WAV。

```sh
python3 tools/tune_key_sound.py SRC.wav assets/y2k/sounds/key-press.wav
```

## 试听

```sh
cmake --build build --target key_sound_demo
./build/key_sound_demo build/key-sounds
mpv --no-video build/key-sounds/*.wav
```

每种情形渲染成一对文件：`<名字>.wav` 按规则，`<名字>-plain.wav` 关掉规则
（每次按下都全音量、居中、不切断、不叠命中层，也就是规则之前的样子）。

| 文件 | 内容 |
| --- | --- |
| `single` | 四个键轮流按一次：听每个键的音高和左右 |
| `chord` | 两键、三键、四键和弦 |
| `run` | 比音效还密的连打：单键，然后两键交替 |
| `hit-and-miss` | 命中和空按交替 |
| `hold` | 长按完成（松开有声）和提前松开（无声） |
