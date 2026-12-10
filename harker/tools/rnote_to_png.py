#!/usr/bin/env python3
"""把 rnote 的画导出成 PNG。

rnote 的 .rnote 文件是 gzip 压缩的 JSON:笔画、颜色、文字都在里面。在这里
渲染出来,一是编码代理能直接看图(它读不了笔迹),二是省得手工导出图片。

用法:
    python3 tools/rnote_to_png.py docs/design/game-screen/sketch-01.rnote \
        [-o docs/design/game-screen/sketch-01.png]
"""

import argparse
import gzip
import json
import os
import sys

from PIL import Image, ImageDraw, ImageFont

# 画文字用的字体。找不到就退回 PIL 的默认位图字体(只有 ASCII)。
CJK_FONTS = [
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/opentype/noto/NotoSerifCJK-Regular.ttc",
    "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
]


def load_font(size):
    for path in CJK_FONTS:
        if os.path.isfile(path):
            try:
                return ImageFont.truetype(path, size)
            except OSError:
                continue
    return None


def color_of(style):
    c = style.get("stroke_color") or style.get("color") or {}
    r = int(round(c.get("r", 0.0) * 255))
    g = int(round(c.get("g", 0.0) * 255))
    b = int(round(c.get("b", 0.0) * 255))
    a = c.get("a", 1.0)
    if a >= 0.999:
        return (r, g, b)
    return (r, g, b, int(round(a * 255)))


def stroke_points(brush):
    """The points of a brush stroke, from the start and the segments."""
    path = brush.get("path", {})
    points = []
    start = path.get("start")
    if start:
        points.append(tuple(start["pos"]))
    for segment in path.get("segments", []):
        if "lineto" in segment:
            points.append(tuple(segment["lineto"]["end"]["pos"]))
    return points


def render(rnote_path, png_path):
    with gzip.open(rnote_path, "rb") as f:
        doc = json.loads(f.read())

    engine = doc["data"]["engine_snapshot"]
    camera = engine["camera"]
    offset = camera.get("offset", [0.0, 0.0])
    size = camera.get("size", [1920.0, 1080.0])
    zoom = camera.get("zoom", 1.0) or 1.0

    width = int(round(size[0] / zoom))
    height = int(round(size[1] / zoom))
    left = offset[0]
    top = offset[1]

    image = Image.new("RGBA", (width, height), (255, 255, 255, 255))
    draw = ImageDraw.Draw(image)

    def to_canvas(point):
        return (point[0] - left, point[1] - top)

    for component in engine["stroke_components"]:
        value = component.get("value")
        if not value:
            continue

        if "brushstroke" in value:
            brush = value["brushstroke"]
            style = (brush.get("style") or {}).get("smooth", {})
            points = [to_canvas(p) for p in stroke_points(brush)]
            if len(points) == 1:
                x, y = points[0]
                r = style.get("stroke_width", 2.0) / 2.0
                draw.ellipse([x - r, y - r, x + r, y + r], fill=color_of(style))
            elif len(points) > 1:
                width_px = max(1, int(round(style.get("stroke_width", 2.0))))
                draw.line(points, fill=color_of(style), width=width_px, joint="curve")

        elif "shapestroke" in value:
            shape = value["shapestroke"]
            style = (value["shapestroke"].get("style") or {}).get("smooth", {})
            kind = shape.get("shape", {})
            if "line" in kind:
                line = kind["line"]
                a = to_canvas(line["start"])
                b = to_canvas(line["end"])
                width_px = max(1, int(round(style.get("stroke_width", 2.0))))
                draw.line([a, b], fill=color_of(style), width=width_px)

        elif "textstroke" in value:
            text = value["textstroke"]
            style = text.get("text_style", {})
            transform = text.get("transform", {}).get("affine", [1, 0, 0, 1, 0, 0, 0, 0, 1])
            x = transform[6] - left
            y = transform[7] - top
            size_px = int(round(style.get("font_size", 16.0)))
            font = load_font(size_px)
            fill = color_of(style)
            for i, line in enumerate(text.get("text", "").split("\n")):
                draw.text((x, y + i * size_px * 1.3), line, fill=fill, font=font)

    image.convert("RGB").save(png_path)
    print(f"{png_path} {width}x{height} ({len(engine['stroke_components'])} 个笔画)")


def dump(rnote_path):
    """Print the strokes as JSON: the exact colours, widths, points and text.

    A picture can be looked at, but its colours and positions cannot be read
    off it. This is where they come from.
    """
    with gzip.open(rnote_path, "rb") as f:
        doc = json.loads(f.read())

    engine = doc["data"]["engine_snapshot"]
    camera = engine["camera"]
    offset = camera.get("offset", [0.0, 0.0])
    size = camera.get("size", [1920.0, 1080.0])
    zoom = camera.get("zoom", 1.0) or 1.0

    out = {
        "viewport": {
            "left": offset[0],
            "top": offset[1],
            "width": size[0] / zoom,
            "height": size[1] / zoom,
        },
        "strokes": [],
        "texts": [],
        "lines": [],
    }

    for component in engine["stroke_components"]:
        value = component.get("value")
        if not value:
            continue
        if "brushstroke" in value:
            brush = value["brushstroke"]
            style = (brush.get("style") or {}).get("smooth", {})
            out["strokes"].append({
                "points": [[round(p[0], 2), round(p[1], 2)]
                           for p in stroke_points(brush)],
                "width": style.get("stroke_width", 1.0),
                "color": color_of(style),
            })
        elif "shapestroke" in value:
            shape = value["shapestroke"].get("shape", {})
            if "line" in shape:
                out["lines"].append({
                    "start": [round(v, 2) for v in shape["line"]["start"]],
                    "end": [round(v, 2) for v in shape["line"]["end"]],
                })
        elif "textstroke" in value:
            text = value["textstroke"]
            transform = text.get("transform", {}).get("affine", [1, 0, 0, 1, 0, 0, 0, 0, 1])
            style = text.get("text_style", {})
            out["texts"].append({
                "text": text.get("text", ""),
                "x": round(transform[6] - offset[0], 2),
                "y": round(transform[7] - offset[1], 2),
                "size": style.get("font_size", 16.0),
                "color": color_of(style),
            })

    print(json.dumps(out, ensure_ascii=False, indent=1))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rnote", help="the .rnote file to render")
    parser.add_argument("-o", "--out", help="the PNG to write (default: next to the file)")
    parser.add_argument("--dump", action="store_true",
                        help="print the strokes as JSON instead of drawing a picture")
    args = parser.parse_args()

    if args.dump:
        dump(args.rnote)
        return
    out = args.out or os.path.splitext(args.rnote)[0] + ".png"
    render(args.rnote, out)


if __name__ == "__main__":
    sys.exit(main())
