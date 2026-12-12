# harker

四键下落式音游。源码在 `src/`,文档在 `docs/`。

## 分层与硬规则

```
src/core/      判定核心。只依赖 C++ 标准库,判定用整数微秒
src/platform/  平台层:窗口输入、平台原生音频、宿主时钟
src/app/       呈现层
  theme/ paint/ resources/ environment.*   环境:配色、画法、素材、屏幕栈
  ui/                                     外观层:色块、控件、碎裂
  menu/ game/ overlay/                    屏幕:各自画自己那一屏
  app.cpp main.cpp config.cpp            组装:主循环、屏幕切换、配置读写
```

改任何东西之前先守这几条:

1. **不改 `src/core/**`。** 「同一份输入在任何机器上逐音符一致」是硬指标,
   判定走整数微秒、不经过浮点。判定一旦和画面耦合,这条就废了。
2. **画面不参与判定。** 判定只在 `Session::advance` 里发生。
3. **位置只用 `state.song_now` 推**,不用 `host_now_ns`。
4. **不改 `ViewState` 指向的对象**(全是 const 指针);需要新数据就在
   `ViewState` 里加字段,并在 `App` 里填上。
5. **`lane_down` 只用于显示。**
6. **屏幕文件里不出现 `SDL_Render*`、不出现字面量颜色、不自己 `present`。**
   要画走 `Frame::paint`,配色走 `Frame::theme`,呈现只有 `Environment::present()`
   一处(`environment.cpp`)。
7. **不新增构建依赖。** 只用已链接的 SDL3 核心。字体走烘焙好的位图 atlas
   (`assets/y2k/fonts/`),PNG 用核心的 `SDL_LoadPNG`,不要引 SDL3_ttf / SDL3_image。
8. **改窗口里的中文文案要重跑 `python3 tools/bake_font_atlas.py`** 并把 PNG 和
   `src/app/font_atlas_data.hpp` 一起提交。图集里没有的字会被静默跳过。

更细的契约见 `docs/presentation-api.md`。

## 共用检出上的规矩

这个仓库同时有多个会话在改。**动 git 之前先 `git status`,看清工作树里有什么,
再决定提交什么。**

1. **禁止 `git add -A`,也不要用 `git add .`。** 只 `git add` 自己动过的文件。
   曾经有一次 `git add -A` 把别的会话正在改的 385 行代码扫进了一个标题写着
   「文档」的提交,让别人按标题找不到修复。
2. **提交前看 `git diff --cached`**,确认里面只有自己的东西。
3. **提交信息写清楚改了什么和为什么**,不要只写「修 bug」。
4. **不要替别的会话提交或合并它们的分支。** 需要的话把补丁给出来,
   由有提交权的人贴上去。
5. 别的会话正在编辑的 worktree 里有未提交的改动时,不要动它 —— 那些改动会随
   会话一起消失,但那是它主人的事。

## 文档索引

| 文档 | 讲什么 |
| --- | --- |
| `README.md` | 怎么构建、怎么跑、几个设计决定 |
| `docs/presentation-api.md` | 表现层的契约:数据从哪来、能改什么、不能改什么 |
| `docs/key-sounds.md` | 按键音效的规则、跟着旋律走的算法、素材和试听方法 |
| `docs/portability.md` | 各层的可移植性:接一个平台要做什么 |
| `docs/cross-platform-porting-review.md` | 跨平台评估的评审记录 |
| `docs/prompts/*.md` | 各项工作的规格说明(菜单、3D 绑键、拟物化、暂停结算) |

## 当前状态

- **菜单和浮窗是终端风格。** 2026-12-09 用户定：文字用等宽终端字体（深蓝黑底，冷白正文，琥珀和
  薄荷绿点缀）；结构（路面、边框、面板、控件）用图形画，线 2–4 像素、带柔边，不要 1 像素细线。
  选中项和当前按钮是琥珀到薄荷绿的色块；确认菜单项和命中音符时，色块被刀光切开、两色错位、炸开。
  设计稿在 `docs/design/terminal-2026-12-09/`，契约见 `docs/presentation-api.md`。
- **打歌画面是蒸汽波风格**(2026-12-12 用户定,同日按反馈改过一版)。用终端的配色画蒸汽波的黄昏:
  深蓝黑地面、藏在路后面的条纹太阳、玻璃路面、路两侧跟着音乐伸缩的频谱射线
  (`game/spectrum.*` `game/visualizer.*`,`quality` 决定画多少,帧率跟不上会自动降档)。
  路从屏幕顶端铺到判定线,占满全屏;判定线以上按透视收窄,以下仍是输入用的平面列。
  音符是**双层透视全息**的:半透明,一层亮边围着,里面浮着第二层壳,路面透得过来;
  音符躺在路上,远边窄近边宽,朝灭点倾(`view.cpp` 的 `ensure_skin` 烘焙图集,
  `depth_at_y` 换深度)。
  配色和尺寸在 `Theme::Color::Vapor` 和 `Theme::Layout::Game`。
  设计稿和对照表在 `docs/design/vaporwave-2026-12-11/`。
- **按键声跟着音乐走。** 触发逻辑照 BanG Dream! 的「ライブ中のSE」:按下就响,不看判定,
  长按拖到尾端再松开才有收尾音。键声本身是**当前音乐的那一小段**(按下时刻往后 90 毫秒,
  按那条轨的音高,比音乐响),机械音只是没有音乐可切时的退路。音高、音量和**样式**取自
  可视化那套频谱(`game/spectrum.*` `game/melody.*`):音高是旋律相对这首歌自己音区的高度
  (落到五声音阶上),音量跟着歌曲响度,样式在「圆厚」和「清脆」两层键音之间换。
  规则和素材见 `docs/key-sounds.md`。
- **3D 桌面、Win98 拟物件、壁纸功能已经删掉。** 软盘库和改键台是菜单里的两页。
- **呈现层收在一个环境里。** 换配色改 `theme.hpp` 的 `Theme::Color`，换尺寸改
  `Theme::Layout`;屏幕文件不直接调 SDL,颜色只从 `Frame::theme` 读。
