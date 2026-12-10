# IBM_VGA_8x16

![Font grid](grid.png)

- Font name: IBM_VGA_8x16
- Source URL: https://int10h.org/oldschool-pc-fonts/download/oldschool_pc_font_pack_v2.2_FULL.zip#Px437_IBM_VGA_8x16.ttf
- License and exact licensing notes: CC BY-SA 4.0 (Oldschool PC Font Pack v2.2)
- Format type: TTF (pixel outline)
- Approximate glyph size: 8x16
- Character coverage if known: CP437 + ASCII
- Whether it is monospaced: Yes
- stroke-efficiency (1-10): 9
- Any caveats: Hardware-authentic bitmap revival; some CP437 line/block characters are denser than plain ASCII strokes.

## Preview generation

```bash
./tools/snatch-1.0.0-linux-x86_64/snatch \
  --plugin-dir ./tools/snatch-1.0.0-linux-x86_64/plugins \
  --extractor ttf_extractor \
  --extractor-parameters "input=source/fonts/oldschool_ibm_vga_8x16/Px437_IBM_VGA_8x16.ttf,first_ascii=32,last_ascii=126,font_size=16" \
  --exporter png \
  --exporter-parameters "output=source/fonts/oldschool_ibm_vga_8x16/grid.png,columns=16,rows=6" 
```
