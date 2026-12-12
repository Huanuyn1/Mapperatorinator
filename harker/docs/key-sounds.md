# 按键音效

打歌时的按键声在 `src/app/key_sound.*`（`KeySound`）。它不参与判定：判定只在 `Session::advance` 里发生。

## 触发逻辑：照 BanG Dream! 的做法

参照《BanG Dream! Girls Band Party!》的「ライブ中のSE」：**敲击声是操作本身的 SE**，
不是判定的结果。键按下去就响，跟这条轨道上有没有音符无关；判定早一点晚一点，
声音都不跟着挪。因此：

- **每次按下都响**，全音量，命中与否一个音量。
- **时机只看按键本身**，不看判定。官方 FAQ 也把「判定时机的调整」和「SE 的时机」
  分成两件事；低延迟模式缩短的是「按下图标到 SE 响起」的时间，本项目同样走这条：
  声音在收到按键的那一刻就排进环形缓冲，由音频线程立刻混进去。
- **长按的收尾是第二个声音**：长按拖到尾端再松开才响，提前松开不响。

这条逻辑换来的是手感：声音跟着手指走，判定错不错都在耳朵之外。

至于「空按会不会响」——官方没有明确说法，本项目选择**响**：BanG Dream! 的低延迟模式
把按键到 SE 的时间压到最低，如果空按是静音的，玩家反而会想去踩没有音符的地方。
这一条是本项目的判断，不是官方规则。

## 规则

| 情形 | 怎么响 |
| --- | --- |
| 按下 | 键音，全音量（素材峰值 1.0，乘 `kMakeup` 1.8 后由限幅压在满刻度以内） |
| 同一条轨道按下时上一声还没完 | 上一声 4 毫秒淡出切断，连打不糊成一团 |
| 同一个键连着按 | 每次音高差 ±6 音分，不至于两声一模一样 |
| 四个键 | 各有音高（外侧 ±35 音分）和左右声像（恒定功率） |
| 和弦（相邻两下不超过 15 毫秒，整个和弦不超过 45 毫秒） | 第一声全音量，之后每声 60%；和弦是更厚，不是更响 |
| 键还按着又来一次按下 | 忽略：那是轴体抖动 |
| 长按完成、松开 | 第二声收尾音（80%），更亮 |
| 长按提前松开 | 无声 |

所有数字都是 `KeySound` 里的 `constexpr`，改那一处即可。

混音上有两道软限幅（`tanh` 曲线，拐点 0.9）：

1. **按键总线**：和弦叠在一起不会冲破满刻度。
2. **整条总线**（`KeySound::limit`）：音乐 + 按键的总和过限幅。音乐本身已经很大，
   按键又是特意调响的，不限的话总输出会超过 1.0，在声卡端被硬削波，听起来是「炸」。

## 素材

| 文件 | 用途 | 来源 | 许可 |
| --- | --- | --- | --- |
| `assets/y2k/sounds/key-press.wav` | 按键音 | Holy Panda + Quaver hit + osu! normal-hitnormal 的混合 | CC BY-NC 4.0 |
| `assets/y2k/sounds/key-end.wav` | 长按收尾音 | osu! normal-hitclap + Quaver hitclap + Holy Panda 的混合 | CC BY-NC 4.0 |

> **这两个文件是「不可商用」的。** 混合里有两层是 CC BY-NC 4.0（osu! 和 Quaver 的资源），
> 混合后的整体同样只能非商业使用、且要署名。许可全文和逐层的署名在
> `assets/y2k/sounds/LICENSE-key-sounds.txt`。
> 要能商用，就把其中一层换成许可宽松的录音（CC0 的键盘声之类）。

两个文件都由 `tools/mix_key_sound.py` 从原始录音混出来：每层转单声道、裁掉起音前的静音
（不裁的话按键声会晚几毫秒）、去掉低频隆隆声、峰值归一、按分贝增益叠加、整体软饱和
（同样的峰值听起来更响更密）、最后归一到峰值 1.0。

```sh
python3 tools/mix_key_sound.py assets/y2k/sounds/key-press.wav \
  SRC_HOLY_PANDA.wav:0 SRC_QUAVER_HIT.wav:-2 SRC_OSU_HITNORMAL.wav:-5:0:200 \
  --peak 1.0 --drive 2.2
```

## 响度

按键声要和音乐抢耳朵,所以它是**故意比音乐响**的:

| | 峰值 | 0–50 毫秒的 rms(文件) | 混进音乐后占音乐的比例 |
| --- | --- | --- | --- |
| 旧的 Holy Panda 单层 | 0.50 | 0.051 | 0.19（只有音乐的五分之一，等于听不见） |
| 现在 | 1.00 | 0.369 | 2.51（比音乐还响两倍半） |

最后一列是这么量的:把按键声按游戏的总音量(0.78)和 makeup 叠到一段满刻度的音乐上,
走完游戏里按键总线和总线两道限幅,再看击打那 50 毫秒里按键声占多少(音乐本身的 rms
是 1.00)。

要让键声再压过音乐一点,能动的旋钮有两个:素材的密度（`--drive`,越大越密）和
`KeySound::kMakeup`（越大越响,但也会把瞬态压平）。两样都到头之后,还能做的就是
在击打时把音乐压下去（侧链 ducking），代价是连打时音乐会跟着一起抖。

素材缺失时退回 `make_click()` / `make_tick()` 的合成音。

## 试听

```sh
cmake --build build --target key_sound_demo
./build/key_sound_demo build/key-sounds assets/y2k
mpv --no-video build/key-sounds/*.wav
```

每种情形渲染成一对文件：`<名字>.wav` 按规则，`<名字>-plain.wav` 关掉规则
（每次按下都按原文件音量响、不切断、不叠收尾音，也就是规则之前的样子）。

带音乐一起听（第二、三个参数是素材目录和音乐文件）：

```sh
./build/key_sound_demo build/key-sounds assets/y2k some-song.wav
```

这时多出 `<名字>-music.wav` 和 `<名字>-music-plain.wav`：按键按游戏的默认音量
（总音量 0.8、按键音量 0.7）叠在音乐上，总和走整条总线的限幅。
**音量够不够只能这样听**——单独听按键永远比混在音乐里听着大。

| 文件 | 内容 |
| --- | --- |
| `single` | 四个键轮流按一次：听每个键的音高和左右 |
| `chord` | 两键、三键、四键和弦 |
| `run` | 比音效还密的连打：单键，然后两键交替 |
| `hold` | 长按完成（松开有声）和提前松开（无声） |

## 参考

- BanG Dream! 的 SE 做法：<https://bang-dream.bushimo.jp/faq>（SE 的时机与判定时机是两件事）、
  <https://gamezet.net/garupa/46133>（打击声与 flick 声）、<https://oyayubibd.com/settings>（低延迟模式）
- 混合用的三份公开素材：<https://github.com/ppy/osu-resources>、
  <https://github.com/Quaver/Quaver.Resources>、<https://github.com/tplai/kbsim>
