#!/usr/bin/env python3
"""Converts the JPEG wallpapers to PNG.

Run from the repository root:

    python3 tools/convert_wallpapers.py

SDL's built-in image loader reads PNG and BMP, not JPEG, and the game adds no
image library, so the JPEG wallpapers under assets/y2k/wallpapers/ are converted
once here. The results go to assets/y2k/wallpapers/png/, at most 1280 pixels
wide, which is the size of the game's canvas. This is a one-off data step: the
build does not need Pillow.
"""
import glob
import os

from PIL import Image

SOURCE = "assets/y2k/wallpapers"
TARGET = os.path.join(SOURCE, "png")
MAX_WIDTH = 1280


def main():
    os.makedirs(TARGET, exist_ok=True)
    for path in sorted(glob.glob(os.path.join(SOURCE, "*", "*.jpg"))):
        image = Image.open(path).convert("RGB")
        if image.width > MAX_WIDTH:
            height = round(image.height * MAX_WIDTH / image.width)
            image = image.resize((MAX_WIDTH, height), Image.LANCZOS)
        out = os.path.join(TARGET, os.path.splitext(os.path.basename(path))[0] + ".png")
        image.save(out, optimize=True)
        print(f"{out}: {image.size[0]}x{image.size[1]}, {os.path.getsize(out) // 1024} KB")


if __name__ == "__main__":
    main()
