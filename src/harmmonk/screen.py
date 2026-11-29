"""HarmMonk screen image (128x64, 1 bpp): phase-opposed harmonic waves & title.

The image is the PNG `screen.png` next to this file: it looks as on the pedal:
pixels darker than mid-grey are dark (set bits in the ZDL picture).
build.py calls draw(), which loads it. Edit the PNG (or --gen) to change it.

    python -B screen.py            # check screen.png (knob slots, RLE size)
    python -B screen.py --gen      # (re)draw screen.png from generate()

KNOB_SLOTS must stay light: build.py puts HarmMonk's invisible 1x1 knobs
there (the firmware draws the knobs on top of the picture).
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.append(str(HERE.parent.parent / "build"))

from screen_image import Canvas  # noqa: E402

W, H = 128, 64
KNOB_SLOTS = [(1, 0), (126, 0), (127, 0)]
SOURCE = HERE / "screen.png"


def _box(c: Canvas, x0: int, y0: int, x1: int, y1: int, v: int) -> None:
    for y in range(y0, y1 + 1):
        c.hline(x0, x1, y, v)


def _draw_text_2x(c: Canvas, x0: int, y0: int, text: str, v: int) -> None:
    glyphs = dict(Canvas._FONT, Y=["101", "101", "010", "010", "010"])
    x = x0
    for ch in text:
        glyph = glyphs.get(ch)
        if glyph:
            for ry, row in enumerate(glyph):
                for rx, bit in enumerate(row):
                    if bit == "1":
                        _box(c, x + rx * 2, y0 + ry * 2, x + rx * 2 + 1, y0 + ry * 2 + 1, v)
        x += 8


def generate() -> Canvas:
    """Harmonic Monk badge: dark rounded frame with two 180-deg phase-opposed
    waves and bold HARM / MONK title."""
    c = Canvas()

    # Outer rounded border (leave top row light for KNOB_SLOTS at (1,0), (126,0), (127,0))
    x0, y0, x1, y1 = 10, 4, 117, 60
    c.hline(x0 + 2, x1 - 2, y0, 1)
    c.hline(x0 + 2, x1 - 2, y1, 1)
    c.vline(x0, y0 + 2, y1 - 2, 1)
    c.vline(x1, y0 + 2, y1 - 2, 1)
    for cx, cy in ((x0 + 1, y0 + 1), (x1 - 1, y0 + 1), (x0 + 1, y1 - 1), (x1 - 1, y1 - 1)):
        c.px(cx, cy, 1)

    # Dark title banner on the left/top half
    _box(c, x0 + 4, y0 + 4, 54, y1 - 4, 1)
    _draw_text_2x(c, x0 + 8, y0 + 10, "HARM", 0)
    _draw_text_2x(c, x0 + 8, y0 + 30, "MONK", 0)

    # Right half: two 180-deg phase-opposed harmonic tremolo waves
    wx0, wx1 = 60, 112
    ymid = 32
    # Center dashed axis
    for x in range(wx0, wx1 + 1, 3):
        c.px(x, ymid, 1)

    for x in range(wx0, wx1 + 1):
        ph = 2.0 * math.pi * (x - wx0) / 26.0
        y_hi = int(round(ymid - 16.0 * math.sin(ph)))
        y_lo = int(round(ymid + 16.0 * math.sin(ph)))
        # High-band wave (solid 2px thick)
        c.px(x, y_hi, 1)
        c.px(x, max(y0 + 4, y_hi - 1), 1)
        # Low-band wave (180 deg out of phase, dotted)
        if (x & 1) == 0:
            c.px(x, y_lo, 1)
            c.px(x, min(y1 - 4, y_lo + 1), 1)

    return c


def check_slots(c: Canvas) -> None:
    for x, y in KNOB_SLOTS:
        assert not any(c.pixels[y + z][x] for z in range(8)), f"knob slot {x},{y} not light"


def draw() -> Canvas:
    """The screen image, loaded from SOURCE."""
    from PIL import Image
    img = Image.open(SOURCE).convert("L")
    assert img.size == (W, H), f"{SOURCE.name} is {img.size}, need {W}x{H}"
    c = Canvas()
    for y in range(H):
        for x in range(W):
            c.px(x, y, 1 if img.getpixel((x, y)) <= 127 else 0)
    check_slots(c)
    return c


def save_png(c: Canvas, path: Path) -> None:
    from PIL import Image
    img = Image.new("L", (W, H))
    for y in range(H):
        for x in range(W):
            img.putpixel((x, y), 0 if c.pixels[y][x] else 255)
    img.save(path)


if __name__ == "__main__":
    from screen_image import encode_zoom_rle
    if "--gen" in sys.argv:
        save_png(generate(), SOURCE)
        print("wrote", SOURCE)
    print(f"{SOURCE.name}: knob slots light, RLE {len(encode_zoom_rle(draw()))} B")
