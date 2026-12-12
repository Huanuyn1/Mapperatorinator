# y2k —— 千禧年风格素材

下载来的成品素材，涵盖 Windows 98 / 2000 年代网页窗口外观、终端配色、像素字体、图标、壁纸和音效。
本目录里的每个文件都来自上游仓库，没有改动上游代码。

| 目录 | 内容 | 来源 | 许可 |
| --- | --- | --- | --- |
| `web-window/98.css/` | Win98 窗口 CSS（`dist/98.css` 是预构建版）、标题栏按钮 SVG、MS Sans Serif 字体 | [jdan/98.css](https://github.com/jdan/98.css) | MIT |
| `web-window/xp.css/` | WinXP 窗口 CSS（`dist/XP.css` 预构建版）、Perfect DOS VGA 字体 | [botoxparty/XP.css](https://github.com/botoxparty/XP.css) | MIT |
| `web-window/win98-site-kit/` | 完整的可拖拽 Win98 桌面（HTML/CSS/JS + 背景 + 像素图标） | [rohinshanker/win98-site-kit](https://github.com/rohinshanker/win98-site-kit) | MIT |
| `web-window/win98-template/` | 整页 Win98 桌面模板 | [pollygon-dev/WIN98-template](https://github.com/pollygon-dev/WIN98-template) | Unlicense（公共领域） |
| `web-window/khidki-2004/` | 2000 年代光泽玻璃风（真·Y2K）桌面，含配套壁纸 | [shriyashekatkar25-byte/khidki-2004](https://github.com/shriyashekatkar25-byte/khidki-2004) | MIT |
| `icons/win98-icons/` | 1757 个 Win98 PNG 图标 | [zhaotianff/Win98-Icons](https://github.com/zhaotianff/Win98-Icons) | MIT |
| `fonts/vt323/` | VT323 终端像素字体 | [Google Fonts](https://fonts.google.com/specimen/VT323) | SIL OFL 1.1 |
| `fonts/silkscreen/` | Silkscreen 像素字体 | [Google Fonts](https://fonts.google.com/specimen/Silkscreen) | SIL OFL 1.1 |
| `fonts/departure-mono/` | Departure Mono，照着 Win95 控制台做的等宽字体 | [rektdeckard/departure-mono](https://github.com/rektdeckard/departure-mono) | MIT |
| `fonts/px437/` | Px437 IBM VGA 8x16，CP437 全字符集点阵字体 | [retro-vault/font-vault](https://github.com/retro-vault/font-vault)（源自 Oldschool PC Font Pack） | CC BY-SA 4.0 |
| `fonts/ms-sans-serif/` | MS Sans Serif，原版位图风 UI 字体 | 随 98.css 分发 | 见目录内 `LICENSE.txt` |
| `terminal-themes/retro/kitty/` | 复古终端配色（kitty `.conf`）：Retro、CRT Amber、Green Phosphor CRT 等 10 套 | [mbadolato/iTerm2-Color-Schemes](https://github.com/mbadolato/iTerm2-Color-Schemes) | MIT |
| `terminal-themes/retro/alacritty/` | 同一批配色的 alacritty `.toml` 版本 | 同上 | MIT |
| `wallpapers/y2k-glossy/` | Y2K 光泽风桌面截图 | 随 khidki-2004 分发 | MIT |
| `wallpapers/win98-desktop/` | Win98 桌面背景（day / sunset / sunrise / night / 山景） | 随 win98-site-kit 分发 | MIT |
| `sounds/win98/` | Win98 系统音效（开机、叮、错误、回收站……） | [MCPlayer2015/all-windows-sounds](https://github.com/MCPlayer2015/all-windows-sounds) | 微软版权，见下 |
| `sounds/key-press.wav` | 打歌按键音（圆厚的一层）：Holy Panda 轴体声 + osu! 打击音 + Cherry MX 青轴声的混合（去静音、去隆隆声、饱和、峰值 1.0） | [tplai/kbsim](https://github.com/tplai/kbsim)（经 [devalade/klacky](https://github.com/devalade/klacky)）、[ppy/osu-resources](https://github.com/ppy/osu-resources)、[hainguyents13/mechvibes](https://github.com/hainguyents13/mechvibes) | CC BY-NC 4.0（含 NC 层），见 `sounds/LICENSE-key-sounds.txt` |
| `sounds/key-bright.wav` | 打歌按键音（清脆的一层）：Cherry MX 青轴单键声，音乐亮的时候换上去 | 同上 | CC BY 4.0，见 `sounds/LICENSE-key-sounds.txt` |
| `sounds/key-end.wav` | 长按完成时的收尾音：osu! 拍手 + Quaver 拍手 + Holy Panda 轴体声的混合 | [ppy/osu-resources](https://github.com/ppy/osu-resources)、[Quaver/Quaver.Resources](https://github.com/Quaver/Quaver.Resources)、[tplai/kbsim](https://github.com/tplai/kbsim) | CC BY-NC 4.0（含 NC 层），见 `sounds/LICENSE-key-sounds.txt` |


## 收集方式

上游都是 GitHub 仓库：仓库本体用 `git clone --depth 1` 拉，字体、预构建 CSS 和几份小文件
走 GitHub contents API 拿（这台机器上 clone 大仓库不稳，API 更可靠）。
各目录里的 `.git` 已删除，需要更新时重新 clone 对应仓库即可。
