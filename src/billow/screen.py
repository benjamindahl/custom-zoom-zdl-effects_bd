"""Billow screen image (128x64, 1 bpp): boutique stompbox with two-crest 8-bit ocean
wave merged with BILLOW typography, labels above circular knob placeholders
(Speed, Depth, Wave) with indicator lines.

    python -B screen.py            # check screen.png (knob bounds, RLE size)
    python -B screen.py --gen      # (re)draw screen.png from generate()
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.append(str(HERE.parent.parent / "build"))

from screen_image import Canvas  # noqa: E402

W, H = 128, 64
KNOB_W, KNOB_H = 20, 15
# (param_id, x, y): 2 = Speed, 3 = Depth, 6 = Wave
KNOB_SLOTS: list[tuple[int, int, int]] = [
    (2, 18, 41),
    (3, 54, 41),
    (6, 90, 41),
]
SOURCE = HERE / "screen.png"

_FONT_3X5 = {
    "A": ["010", "101", "111", "101", "101"],
    "B": ["110", "101", "110", "101", "110"],
    "D": ["110", "101", "101", "101", "110"],
    "I": ["111", "010", "010", "010", "111"],
    "L": ["100", "100", "100", "100", "111"],
    "O": ["010", "101", "101", "101", "010"],
    "P": ["110", "101", "110", "100", "100"],
    "S": ["011", "100", "010", "001", "110"],
    "T": ["111", "010", "010", "010", "010"],
    "V": ["101", "101", "101", "101", "010"],
    "W": ["101", "101", "111", "111", "101"],
}


def _box(c: Canvas, x0: int, y0: int, x1: int, y1: int, v: int) -> None:
    for y in range(y0, y1 + 1):
        c.hline(x0, x1, y, v)


def _draw_text(c: Canvas, x0: int, y0: int, text: str, v: int, scale: int = 1, gap: int = 1) -> None:
    x = x0
    step = 3 * scale + gap
    for ch in text:
        glyph = _FONT_3X5.get(ch)
        if glyph:
            for ry, row in enumerate(glyph):
                for rx, bit in enumerate(row):
                    if bit == "1":
                        _box(c, x + rx * scale, y0 + ry * scale, x + (rx + 1) * scale - 1, y0 + (ry + 1) * scale - 1, v)
        x += step


def _draw_knob_circle(c: Canvas, kx: int, ky: int, angle_deg: float) -> None:
    """Draw a clean 13x13 pixel circle with an indicator line inside the 20x15 slot."""
    cx = kx + KNOB_W // 2
    cy = ky + KNOB_H // 2
    r = 6
    # Crisp midpoint-style 1-px ring
    for dy in range(-r, r + 1):
        for dx in range(-r, r + 1):
            d2 = dx * dx + dy * dy
            if (r - 0.65) ** 2 <= d2 <= (r + 0.55) ** 2:
                c.px(cx + dx, cy + dy, 1)
    # Indicator line from center toward angle_deg (0 = up, negative = left, positive = right)
    rad = math.radians(angle_deg)
    for step in range(0, r):
        px = int(round(cx + step * math.sin(rad)))
        py = int(round(cy - step * math.cos(rad)))
        c.px(px, py, 1)


def generate() -> Canvas:
    """Boutique stompbox faceplate: two-crest ocean wave merged with BILLOW typography,
    SPD/DPT/WAV labels above circular knob placeholders, and footswitch."""
    c = Canvas()

    # 3D stompbox chassis (x=8..118, y=2..60) + 2px right/bottom drop shadow
    x0, y0, x1, y1 = 8, 2, 118, 60
    c.hline(x0 + 2, x1 - 2, y0, 1)
    c.hline(x0 + 2, x1 - 2, y1, 1)
    c.vline(x0, y0 + 2, y1 - 2, 1)
    c.vline(x1, y0 + 2, y1 - 2, 1)
    for cx, cy in ((x0 + 1, y0 + 1), (x1 - 1, y0 + 1), (x0 + 1, y1 - 1), (x1 - 1, y1 - 1)):
        c.px(cx, cy, 1)
    c.vline(x1 + 1, y0 + 3, y1, 1)
    c.vline(x1 + 2, y0 + 4, y1 + 1, 1)
    c.hline(x0 + 3, x1 + 1, y1 + 1, 1)
    c.hline(x0 + 4, x1 + 2, y1 + 2, 1)

    # Full-width two-crest 8-bit ocean wave (x=11..115, y=4..30)
    base_y = 30
    for x in range(11, 116):
        if x < 54:
            t = (x - 11) / 43.0
            crest_y = int(round(22 - 14 * math.sin(min(1.0, t * 1.15) * math.pi * 0.72)))
        elif x < 64:
            t = (x - 54) / 10.0
            crest_y = int(round(15 + 2 * math.sin(t * math.pi)))
        else:
            t = (x - 64) / 51.0
            crest_y = int(round(21 - 12 * math.sin(min(1.0, t * 1.12) * math.pi * 0.75)))
        c.vline(x, crest_y, base_y, 1)

    # Dissolve both wave crests upward into airy 8-bit sea foam & curling spray
    # Crest 1 upper foam breakup (x=24..56, y=5..11)
    for fx, fy in (
        (25, 8), (28, 7), (31, 6), (34, 7), (37, 6), (40, 7), (43, 8),
        (29, 9), (35, 9), (41, 9),
    ):
        c.px(fx, fy, 0)
    for fx, fy in (
        (30, 5), (34, 4), (38, 5), (42, 6), (46, 7), (50, 7),
        (53, 8), (55, 7), (57, 9), (56, 6), (59, 8),
    ):
        c.px(fx, fy, 1)
    _box(c, 48, 11, 53, 12, 0)

    # Crest 2 upper foam breakup & curl (x=78..113, y=5..17)
    for fx, fy in (
        (80, 9), (83, 8), (86, 8), (89, 8), (92, 9), (95, 9),
        (84, 10), (90, 10), (96, 11),
    ):
        c.px(fx, fy, 0)
    for fx, fy in (
        (85, 6), (89, 6), (93, 7), (97, 7), (101, 8), (105, 8),
        (109, 9), (111, 7), (113, 10), (112, 6), (114, 8),
    ):
        c.px(fx, fy, 1)
    _box(c, 99, 14, 107, 15, 0)
    _box(c, 101, 16, 109, 17, 0)

    # Subtle light foam ribbon along the bottom of the wave swell
    for x in range(14, 112):
        if (x % 8) in (0, 1):
            c.px(x, 29, 0)

    # BILLOW typography riding cleanly inside the two-wave swell
    letter_offsets = [
        ("B", 19, 17),
        ("I", 31, 15),
        ("L", 43, 17),
        ("L", 57, 18),
        ("O", 71, 16),
        ("W", 85, 15),
    ]
    for ch, lx, ly in letter_offsets:
        _draw_text(c, lx, ly, ch, 0, scale=2, gap=1)

    # Labels ABOVE the 3 circular knob placeholders (y=34..38)
    labels = ["SPD", "DPT", "WAV"]
    angles = [-35.0, 25.0, -70.0]
    for ((_, kx, ky), lbl, ang) in zip(KNOB_SLOTS, labels, angles):
        cx = kx + KNOB_W // 2
        _draw_text(c, cx - 5, ky - 7, lbl, 1, scale=1, gap=1)
        _draw_knob_circle(c, kx, ky, ang)

    return c


def check_slots(c: Canvas) -> None:
    for pid, kx, ky in KNOB_SLOTS:
        assert 0 <= kx and kx + KNOB_W <= W, f"knob slot pid={pid} x out of bounds"
        assert 0 <= ky and ky + KNOB_H <= H, f"knob slot pid={pid} y out of bounds"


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
    print(f"{SOURCE.name}: 3 circular knob slots (20x15) OK, RLE {len(encode_zoom_rle(draw()))} B")
