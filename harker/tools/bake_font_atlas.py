#!/usr/bin/env python3
"""Bakes the menu's fonts into glyph atlases.

Run from the repository root:

    python3 tools/bake_font_atlas.py

It writes, next to each font, `atlas-<name>-11.png`: the glyphs for ASCII 0x20
to 0x7E in a 16 x 6 grid, white on transparent, so one texture can be tinted to
any colour. The advances of every glyph go to src/app/font_atlas_data.hpp. This
is a one-off data step: the build does not read the fonts and does not need
Pillow.

    Regular  ms-sans-serif/MS Sans Serif.ttf        (not loaded yet, kept for
                                                     the day a tooltip needs it)
    Bold     ms-sans-serif/MS Sans Serif Bold.ttf   the title bars
    Mono     departure-mono/DepartureMono-Regular.otf   the terminal

It also bakes the Chinese glyphs: every character GB2312 encodes (7,445 of
them: the common ideographs, punctuation, kana, full-width Latin) plus every
non-ASCII character that appears in src/app/menu_text.hpp and
src/app/overlay_text.hpp, rendered from Noto Sans CJK SC at 14 pixels
without anti-aliasing, one glyph per cell, into assets/y2k/fonts/cjk/. GB2312
is what makes a song title show: the menu's own strings are a few hundred
characters, and a title is whatever the chart is called. A character that is
in neither is drawn as nothing, silently. Add a Chinese string to the menu,
run this again, and its characters are there.

The playfield has faces of its own: Noto Sans CJK SC Bold, smoothed, at three
sizes, into assets/y2k/fonts/noto-sans-cjk/.

    Hud    22 pixels  the heads-up display and the song title; it has no
                      Chinese atlas of its own: it draws the menu's
                      14-pixel one 22/14 times as large, which costs
                      nothing to load
    Judge  48 pixels  the word of a judgement; its Chinese glyphs are the
                      words of src/app/view_text.hpp
    Combo  96 pixels  the digits of the combo; ASCII only

The Chinese glyphs of the Judge face sit on the same baseline as its Latin
ones, in a cell as tall as the Latin cell.

A few glyphs of the MS Sans Serif faces have outlines that rasterise as a
solid block (in the regular face < > ` |, in the bold face " ' * + , . / < = >
? \\ _ |). Those are taken from the other MS Sans Serif face when it renders
them correctly and are otherwise replaced by a hollow box; the header lists
every substitution.

Licences: MS Sans Serif is a FontStruction by "lou", CC BY-SA 3.0 (see
assets/y2k/fonts/ms-sans-serif/LICENSE.txt); the atlases baked from it are a
derivative under the same licence. Departure Mono is MIT (see
assets/y2k/fonts/departure-mono/LICENSE). Noto Sans CJK is under the SIL Open
Font License 1.1; the glyph atlases baked from it are derivatives and carry
the same licence (assets/y2k/fonts/cjk/LICENSE.txt,
assets/y2k/fonts/noto-sans-cjk/LICENSE.txt).
"""
import os
import sys

from PIL import Image, ImageDraw, ImageFont

FIRST, LAST, COLUMNS = 0x20, 0x7E, 16
PIXEL_SIZE = 11
FONT_ROOT = "assets/y2k/fonts"
# name -> (directory, file, the face a broken glyph is borrowed from)
FONTS = {
    "Regular": ("ms-sans-serif", "MS Sans Serif.ttf", "Bold"),
    "Bold": ("ms-sans-serif", "MS Sans Serif Bold.ttf", "Regular"),
    "Mono": ("departure-mono", "DepartureMono-Regular.otf", "Mono"),
}
# A glyph whose ink covers more than this share of its cell is one of the
# broken outlines. The densest real glyphs (M, W, @, #) stay below it.
MAX_INK = 0.5

CJK_FONT = "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc"
CJK_FAMILY = "Noto Sans CJK SC"
CJK_PIXEL_SIZE = 14  # two cells of the 7px terminal face
# The same face at twice the size, in one bit, for the text that is drawn
# large. The 14-pixel atlas is smoothed, which is right at its own size and
# smears when it is doubled.
CJK_BIG_PIXEL_SIZE = 28
CJK_SOURCES = ["src/app/menu_text.hpp", "src/app/overlay_text.hpp", "src/app/view_text.hpp"]
CJK_DIR = os.path.join(FONT_ROOT, "cjk")
# The Chinese atlas is a 64 x N grid. With the 16 columns of the ASCII atlases
# 7,445 glyphs would make a strip 6,500 pixels tall, taller than many GPUs
# accept; 64 columns keep it under 1,700.
CJK_COLUMNS = 64

# The playfield's faces: Noto Sans CJK SC Bold, smoothed, at three sizes.
SMOOTH_FONT = "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc"
SMOOTH_FAMILY = "Noto Sans CJK SC"
SMOOTH_DIR = os.path.join(FONT_ROOT, "noto-sans-cjk")
# name -> (pixel size, which Chinese glyphs the face gets)
SMOOTH_FACES = {
    "Hud": (22, "none"),
    "Judge": (48, "view"),
    "Combo": (96, "none"),
}
# Transparent pixels on each side of a glyph in its cell, so that the
# bilinear filter has nothing of the next glyph to pick up at the edges.
SMOOTH_PAD = 1


def glyph_image(font, ch, cell_w, cell_h):
    image = Image.new("L", (cell_w, cell_h), 0)
    draw = ImageDraw.Draw(image)
    draw.fontmode = "1"  # no anti-aliasing: these are pixel faces
    draw.text((0, 0), ch, font=font, fill=255)
    return image


def box_image(advance, cell_h):
    image = Image.new("L", (advance, cell_h), 0)
    draw = ImageDraw.Draw(image)
    draw.rectangle([0, 2, advance - 2, cell_h - 3], outline=255)
    return image


def broken(image, advance):
    ink = sum(1 for pixel in image.getdata() if pixel > 127)
    return advance <= 0 or ink > MAX_INK * advance * image.size[1]


def white_on_transparent(mask):
    white = Image.new("L", mask.size, 255)
    return Image.merge("RGBA", (white, white, white, mask))


def bake(fonts, cell_w, cell_h, name):
    """Returns (atlas image, advances, notes)."""
    font = fonts[name]
    advances = [int(round(font.getlength(chr(c)))) for c in range(FIRST, LAST + 1)]
    other = fonts[FONTS[name][2]]
    rows = (LAST - FIRST + 1 + COLUMNS - 1) // COLUMNS
    atlas = Image.new("L", (COLUMNS * cell_w, rows * cell_h), 0)
    notes = []

    for i, code in enumerate(range(FIRST, LAST + 1)):
        ch = chr(code)
        image = glyph_image(font, ch, cell_w, cell_h)
        if broken(image, advances[i]):
            other_advance = int(round(other.getlength(ch)))
            image = glyph_image(other, ch, cell_w, cell_h)
            if broken(image, other_advance):
                image = box_image(advances[i], cell_h)
                notes.append(f"{ch!r} box")
            else:
                advances[i] = other_advance
                notes.append(f"{ch!r} from the other face")
        atlas.paste(image, ((i % COLUMNS) * cell_w, (i // COLUMNS) * cell_h))

    return white_on_transparent(atlas), advances, notes


def metrics(name, cell_w, cell_h, ascent, descent, advances, notes):
    rows = []
    for start in range(0, len(advances), 19):
        rows.append("      " + ", ".join(str(a) for a in advances[start:start + 19]) + ",")
    body = "\n".join(rows)
    note = "// Substituted glyphs: " + (", ".join(notes) if notes else "none") + "."
    return (f"{note}\n"
            f"inline constexpr AtlasMetrics kAtlas{name} = {{\n"
            f"    {cell_w}, {cell_h}, {ascent}, {descent},\n"
            f"    {{\n{body}\n    }},\n}};")


def cjk_font(size=CJK_PIXEL_SIZE):
    """The Simplified Chinese face of the Noto CJK collection."""
    for index in range(16):
        try:
            font = ImageFont.truetype(CJK_FONT, size, index=index)
        except OSError:
            break
        if font.getname()[0] == CJK_FAMILY:
            return font
    raise SystemExit(f"{CJK_FAMILY} not found in {CJK_FONT}")


def gb2312_characters():
    """Every character GB2312 encodes: rows 0xA1 to 0xF7, two bytes each.

    The unassigned code points in those rows (GB2312 leaves holes, and row
    0xF8 is not part of it) do not decode and are skipped.
    """
    characters = set()
    for high in range(0xA1, 0xF8):
        for low in range(0xA1, 0xFF):
            try:
                characters.add(bytes([high, low]).decode("gb2312"))
            except UnicodeDecodeError:
                continue
    return characters


def own_characters():
    """Every non-ASCII character the program's own words use."""
    return {ch for path in CJK_SOURCES for ch in open(path, encoding="utf-8").read()
            if ord(ch) >= 0x80}


def smooth_font(size):
    """The Simplified Chinese face of the Noto CJK collection, in bold."""
    for index in range(16):
        try:
            font = ImageFont.truetype(SMOOTH_FONT, size, index=index)
        except OSError:
            break
        if font.getname()[0] == SMOOTH_FAMILY:
            return font
    raise SystemExit(f"{SMOOTH_FAMILY} not found in {SMOOTH_FONT}")


def bake_smooth_ascii(font):
    """The ASCII glyphs of a smoothed face, on the baseline.

    Returns (atlas image, cell_w, cell_h, ascent, descent, advances).
    """
    ascent, descent = font.getmetrics()
    advances = [int(round(font.getlength(chr(c)))) for c in range(FIRST, LAST + 1)]
    cell_w = max(advances) + 2 * SMOOTH_PAD
    cell_h = ascent + descent
    rows = (LAST - FIRST + 1 + COLUMNS - 1) // COLUMNS
    atlas = Image.new("L", (COLUMNS * cell_w, rows * cell_h), 0)
    for i, code in enumerate(range(FIRST, LAST + 1)):
        image = Image.new("L", (cell_w, cell_h), 0)
        draw = ImageDraw.Draw(image)
        # Anti-aliased, on the baseline `ascent` pixels down the cell.
        draw.text((SMOOTH_PAD, ascent), chr(code), font=font, fill=255, anchor="ls")
        atlas.paste(image, ((i % COLUMNS) * cell_w, (i // COLUMNS) * cell_h))
    return white_on_transparent(atlas), cell_w, cell_h, ascent, descent, advances


def bake_smooth_cjk(font, size, characters):
    """The Chinese glyphs of a smoothed face: one per cell, `size` wide and
    as tall as the Latin cell, on the same baseline. Returns (image, columns)."""
    ascent, descent = font.getmetrics()
    cell_h = ascent + descent
    columns = CJK_COLUMNS
    rows = (len(characters) + columns - 1) // columns
    atlas = Image.new("L", (columns * size, rows * cell_h), 0)
    for i, ch in enumerate(characters):
        image = Image.new("L", (size, cell_h), 0)
        draw = ImageDraw.Draw(image)
        # Centre the ink across the cell; the baseline is the Latin one.
        left, top, right, bottom = font.getbbox(ch)
        x = round((size - (right - left)) / 2 - left)
        draw.text((x, ascent), ch, font=font, fill=255, anchor="ls")
        atlas.paste(image, ((i % columns) * size, (i // columns) * cell_h))
    return white_on_transparent(atlas), columns


# Characters that titles use and GB2312 does not have, or has under another
# code point: the em dash (GB2312's A1AA is U+2015), the middle dot (A1A4 is
# U+30FB), and a few marks that turn up in song names. Then the block and
# shade characters, which are in GBK but not GB2312: the game screen draws
# its big combo and its progress bar out of them.
EXTRA_CHARACTERS = "—–·♪★☆♥♡→←↑↓※〇█▀▄▌▐░▒▓▁▂▃▄▅▆▇▏▎▍▋▊▉▼◀▶"


def bake_cjk():
    """Returns (atlas image, characters) or None when the font is not installed."""
    if not os.path.isfile(CJK_FONT):
        print(f"warning: {CJK_FONT} is not installed; the Chinese atlas is left as it is",
              file=sys.stderr)
        return None
    characters = {ch for path in CJK_SOURCES for ch in open(path, encoding="utf-8").read()
                  if ord(ch) >= 0x80}
    characters |= gb2312_characters()
    characters |= set(EXTRA_CHARACTERS)
    characters = sorted(characters)
    if not characters:
        return None

    font = cjk_font()
    cell = CJK_PIXEL_SIZE
    rows = (len(characters) + CJK_COLUMNS - 1) // CJK_COLUMNS
    atlas = Image.new("L", (CJK_COLUMNS * cell, rows * cell), 0)
    for i, ch in enumerate(characters):
        image = Image.new("L", (cell, cell), 0)
        draw = ImageDraw.Draw(image)
        # No thresholding here, unlike the pixel faces above: a Chinese
        # ideograph at 14 pixels has strokes only a pixel wide, and cutting
        # them to one bit breaks them apart and makes the character unreadable.
        # Centre the glyph's ink in the cell: CJK faces have a tall line box.
        # The offsets have to be whole pixels. Half a pixel down and the top
        # stroke of a glyph lands outside the cell and is lost: 下, 不, 可,
        # 四, 画, 要, 高 and others all lost their first stroke that way.
        left, top, right, bottom = font.getbbox(ch)
        x = round((cell - (right - left)) / 2 - left)
        y = round((cell - (bottom - top)) / 2 - top)
        draw.text((x, y), ch, font=font, fill=255)
        atlas.paste(image, ((i % CJK_COLUMNS) * cell, (i // CJK_COLUMNS) * cell))
    return white_on_transparent(atlas), characters


def bake_smooth_faces(header):
    """Bakes the playfield's faces and appends their metrics to `header`."""
    header += [
        "// The playfield's faces: Noto Sans CJK SC Bold, smoothed, at three sizes.",
        "// Their Chinese glyphs are in atlases of their own, in a cell as tall as the",
        "// Latin one and on the same baseline.",
    ]
    os.makedirs(SMOOTH_DIR, exist_ok=True)
    for name, (size, cjk) in SMOOTH_FACES.items():
        if not os.path.isfile(SMOOTH_FONT):
            print(f"warning: {SMOOTH_FONT} is not installed; the {name} atlas is left as it is",
                  file=sys.stderr)
            header += [f"inline constexpr AtlasMetrics kAtlas{name} = {{0, 0, 0, 0, {{0}}}};",
                       f"inline constexpr CjkAtlas kAtlas{name}Cjk = {{0, 0, 0, 0, \"\"}};", ""]
            continue
        font = smooth_font(size)
        image, cell_w, cell_h, ascent, descent, advances = bake_smooth_ascii(font)
        out = os.path.join(SMOOTH_DIR, f"atlas-{name.lower()}-{size}.png")
        image.save(out, optimize=True)
        print(f"{out}: {image.size[0]}x{image.size[1]}, cell {cell_w}x{cell_h}")
        header.append(metrics(name, cell_w, cell_h, ascent, descent, advances, []))
        header.append(f"inline constexpr int kAtlas{name}Pixels = {size};")
        header.append("")

        if cjk == "none":
            header += [f"inline constexpr CjkAtlas kAtlas{name}Cjk = {{0, 0, 0, 0, \"\"}};", ""]
            continue
        if cjk == "view":
            characters = {ch for ch in open("src/app/view_text.hpp", encoding="utf-8").read()
                          if ord(ch) >= 0x80}
        else:
            characters = own_characters()
            if cjk == "all":
                characters |= gb2312_characters() | set(EXTRA_CHARACTERS)
        characters = sorted(characters)
        image, columns = bake_smooth_cjk(font, size, characters)
        out = os.path.join(SMOOTH_DIR, f"atlas-{name.lower()}-cjk-{size}.png")
        image.save(out, optimize=True)
        literal = "".join(characters).replace("\\", "\\\\").replace('"', '\\"')
        print(f"{out}: {image.size[0]}x{image.size[1]}, {len(characters)} glyphs")
        header += [
            f"inline constexpr CjkAtlas kAtlas{name}Cjk = {{{size}, {cell_h}, {size}, {columns},",
            f"    \"{literal}\"}};",
            "",
        ]

    with open(os.path.join(SMOOTH_DIR, "LICENSE.txt"), "w", encoding="utf-8") as f:
        f.write("The glyph atlases in this directory are baked by tools/bake_font_atlas.py from\n"
                "Noto Sans CJK SC Bold (https://github.com/notofonts/noto-cjk), which is licensed\n"
                "under the SIL Open Font License, Version 1.1\n"
                "(https://openfontlicense.org). The atlases are derivatives and are distributed\n"
                "under the same licence. The font itself is not included here.\n")


def bake_cjk_big():
    """The characters the program's own words use, at twice the size and in
    one bit: for the text drawn large, which has to stay crisp. Returns
    (atlas image, characters) or None when the font is not installed."""
    if not os.path.isfile(CJK_FONT):
        return None
    characters = sorted({ch for path in CJK_SOURCES for ch in open(path, encoding="utf-8").read()
                         if ord(ch) >= 0x80})
    if not characters:
        return None

    font = cjk_font(CJK_BIG_PIXEL_SIZE)
    cell = CJK_BIG_PIXEL_SIZE
    rows = (len(characters) + CJK_COLUMNS - 1) // CJK_COLUMNS
    atlas = Image.new("L", (CJK_COLUMNS * cell, rows * cell), 0)
    for i, ch in enumerate(characters):
        image = Image.new("L", (cell, cell), 0)
        draw = ImageDraw.Draw(image)
        # One bit: no grey edge to turn into a smudge when it is drawn large.
        # At this size the strokes are two pixels wide, so nothing breaks up.
        draw.fontmode = "1"
        left, top, right, bottom = font.getbbox(ch)
        x = round((cell - (right - left)) / 2 - left)
        y = round((cell - (bottom - top)) / 2 - top)
        draw.text((x, y), ch, font=font, fill=255)
        atlas.paste(image, ((i % CJK_COLUMNS) * cell, (i // CJK_COLUMNS) * cell))
    return white_on_transparent(atlas), characters


def main():
    if not os.path.isdir(FONT_ROOT):
        raise SystemExit(f"run this from the repository root ({FONT_ROOT} not found)")

    fonts = {name: ImageFont.truetype(os.path.join(FONT_ROOT, directory, filename), PIXEL_SIZE)
             for name, (directory, filename, _) in FONTS.items()}
    metrics_by_name = {name: font.getmetrics() for name, font in fonts.items()}
    # Every face gets the same cell size, so an atlas can be replaced by
    # another without the layout moving.
    cell_w = max(int(round(font.getlength(chr(c))))
                 for font in fonts.values() for c in range(FIRST, LAST + 1))
    cell_h = max(asc + desc for asc, desc in metrics_by_name.values())

    header = [
        "// Generated by tools/bake_font_atlas.py from the fonts in assets/y2k/fonts/.",
        "// Do not edit by hand.",
        "//",
        "// kAtlasRegular and kAtlasBold are baked from MS Sans Serif, a FontStruction by",
        "// \"lou\" licensed CC BY-SA 3.0; they and the atlas PNGs are a derivative under the",
        "// same licence. kAtlasMono is baked from Departure Mono, MIT licensed. kAtlasCjk is",
        "// baked from Noto Sans CJK SC, SIL Open Font License 1.1. kAtlasHud, kAtlasJudge and",
        "// kAtlasCombo are baked from Noto Sans CJK SC Bold, under the same licence.",
        "#pragma once",
        "",
        "namespace harker::app {",
        "",
        "// One glyph cell of an atlas: its size in pixels, where the baseline sits,",
        "// and the advance of every glyph from ASCII 0x20 to 0x7E.",
        "struct AtlasMetrics {",
        "  int cell_w;",
        "  int cell_h;",
        "  int ascent;",
        "  int descent;",
        "  unsigned char advance[95];",
        "};",
        "",
        "inline constexpr int kAtlasFirst = 0x20;",
        "inline constexpr int kAtlasCount = 95;",
        "inline constexpr int kAtlasColumns = 16;",
        "",
    ]

    for name, (directory, _, _) in FONTS.items():
        image, advances, notes = bake(fonts, cell_w, cell_h, name)
        out = os.path.join(FONT_ROOT, directory, f"atlas-{name.lower()}-{PIXEL_SIZE}.png")
        image.save(out, optimize=True)
        ascent, descent = metrics_by_name[name]
        print(f"{out}: {image.size[0]}x{image.size[1]}, cell {cell_w}x{cell_h}; "
              + ("substituted " + ", ".join(notes) if notes else "no substitutions"))
        header.append(metrics(name, cell_w, cell_h, ascent, descent, advances, notes))
        header.append("")

    header += [
        "// The non-ASCII glyphs: every character GB2312 encodes plus the ones the",
        "// menu uses, one per cell, in the order of `chars` (sorted by code point).",
        "struct CjkAtlas {",
        "  int cell_w;",
        "  int cell_h;",
        "  int advance;  // every glyph is one cell wide",
        "  int columns;",
        "  const char* chars;  // UTF-8",
        "};",
        "",
    ]
    cjk = bake_cjk()
    if cjk is not None:
        image, characters = cjk
        os.makedirs(CJK_DIR, exist_ok=True)
        out = os.path.join(CJK_DIR, f"atlas-cjk-{CJK_PIXEL_SIZE}.png")
        image.save(out, optimize=True)
        literal = "".join(characters).replace("\\", "\\\\").replace('"', '\\"')
        print(f"{out}: {image.size[0]}x{image.size[1]}, {len(characters)} glyphs")
        header += [
            f"inline constexpr CjkAtlas kAtlasCjk = {{{CJK_PIXEL_SIZE}, {CJK_PIXEL_SIZE}, "
            f"{CJK_PIXEL_SIZE}, {CJK_COLUMNS},",
            f"    \"{literal}\"}};",
            "",
        ]
        with open(os.path.join(CJK_DIR, "LICENSE.txt"), "w", encoding="utf-8") as f:
            f.write("The glyph atlas in this directory is baked by tools/bake_font_atlas.py from\n"
                    "Noto Sans CJK SC (https://github.com/notofonts/noto-cjk), which is licensed\n"
                    "under the SIL Open Font License, Version 1.1\n"
                    "(https://openfontlicense.org). The atlas is a derivative and is distributed\n"
                    "under the same licence. The font itself is not included here.\n")
    else:
        # Keep whatever was baked before, so the header still describes it.
        header += ["inline constexpr CjkAtlas kAtlasCjk = {0, 0, 0, 0, \"\"};", ""]

    header += [
        "// The characters the program's own words use, at twice the size and in one",
        "// bit: what large text is drawn with, so that it stays crisp.",
    ]
    big = bake_cjk_big()
    if big is not None:
        image, characters = big
        out = os.path.join(CJK_DIR, f"atlas-cjk-{CJK_BIG_PIXEL_SIZE}.png")
        image.save(out, optimize=True)
        literal = "".join(characters).replace("\\", "\\\\").replace('"', '\\"')
        print(f"{out}: {image.size[0]}x{image.size[1]}, {len(characters)} glyphs")
        header += [
            f"inline constexpr CjkAtlas kAtlasCjkBig = {{{CJK_BIG_PIXEL_SIZE}, {CJK_BIG_PIXEL_SIZE}, "
            f"{CJK_BIG_PIXEL_SIZE}, {CJK_COLUMNS},",
            f"    \"{literal}\"}};",
            "",
        ]
    else:
        header += ["inline constexpr CjkAtlas kAtlasCjkBig = {0, 0, 0, 0, \"\"};", ""]

    bake_smooth_faces(header)

    header.append("}  // namespace harker::app")
    header.append("")
    with open("src/app/font_atlas_data.hpp", "w", encoding="utf-8") as f:
        f.write("\n".join(header))
    print("src/app/font_atlas_data.hpp written")


if __name__ == "__main__":
    main()
