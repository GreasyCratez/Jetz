"""Jetz's two pages as stomp3d scenes, in the flat page's own positions: the pedal and our deck on the butcher-block
desk (PEDAL), and one box for the four spare controls (MORE). make_skin.py --scene exports them, tools/stomp3d/bake.py
bakes them into tools/chassis/ and tools/chassis_more/.
MIT, (c) 2026 GreasyCratez.
"""
import math
import os
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "stomp3d"))
import stomp3d  # noqa: E402
import gc_mark  # noqa: E402
import skin  # noqa: E402
import wordmark  # noqa: E402

SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
K = stomp3d.K

PEDAL = (30, 14, 428, 600)          # the box
FIELD = (52, 34, 436, 594)          # its print field, x0 y0 x1 y1
DIAG = (232, 428)                   # the black / green edge: y at the field's left and right
KNOB_X, KNOB_Y, CASE_KNOB = (130, 244, 358), 130, 102
NAME_Y = 200
TOG = (262, 262)
LED = (206, 282)
FOOT = (244, 490)
MARK_Y = 564

DECK = (484, 14, 770, 600)
COLS = (586, 770, 954, 1138)
ROWS = (104, 236, 368, 500)
DECK_KNOB, NAME_DY, WIN_DY, WIN_W, WIN_H = 60, 45, 72, 100, 25
CURVE = (876, 464, 340, 92)         # the comb picture: x, y, w, h
MARKER = (876, 544, 340, 12)        # MANUAL's little pointer inside it

MORE_BOX = (190, 14, 900, 600)
MORE_X, MORE_TEXT_X = 330, 440

PRINT = (240, 242, 232)
BLACK = (15, 17, 15)
GREEN = (84, 150, 80)               # leaf green, softened to satin (black on it stays above 4.5 : 1)
LIME = (190, 222, 168)              # our deck's pale lime print
DECK_PANEL = (15, 25, 20)


def styles():
    return {"case": dict(shape="dome", height=.40, skirt=(10, 10, 12), cap_color=(20, 20, 23), cap=.80, flutes=30),
            "deck": dict(shape="dome", height=.27, skirt=(14, 18, 15), cap_color=(166, 178, 162), cap_metal=.85, cap=.70, flutes=40)}


def jetz_name(pr, cx, top, width):
    """Black filled letters in a green outline: solid on the green, an inline where they cross the black."""
    m = wordmark.mask(width * K)
    pad = 6 * K
    big = Image.new("L", (m.width + 2 * pad, m.height + 2 * pad), 0)
    big.paste(m, (pad, pad))
    edge = big.filter(ImageFilter.MaxFilter(2 * int(3.2 * K) + 1))
    art = Image.new("RGBA", big.size, GREEN + (255,))
    art.putalpha(edge)
    ink = Image.new("RGBA", big.size, BLACK + (255,))
    ink.putalpha(big)
    art.alpha_composite(ink)
    x0, y0 = cx - art.width / K / 2, top - pad / K
    pr.paste(art, x0, y0)
    pr.note("Jetz wordmark", (cx - width / 2 + 4, top + 6, cx + width / 2 - 4, top + m.height / K - 6), None, BLACK, wide=True)


def build(widgets):
    sc = stomp3d.Scene(
        slabs=[dict(id="pedal", rect=list(PEDAL), height=.92, radius=28, color=(192, 193, 190), finish="hammer", bevel=.16,
                    jacks=[[-1, 334], [-1, 470], [1, 334]]),
               dict(id="deck", rect=list(DECK), height=.40, radius=22, color=(122, 128, 120), finish="hammer", bevel=.08,
                    screws=[[496, 26], [1242, 26], [496, 602], [1242, 602]])],
        styles=styles())
    pr = sc.print
    d = pr.d

    # ---- the print field: black on top, a leaf-green diagonal, a thin green outline ------------------------------
    x0, y0, x1, y1 = FIELD
    d.rounded_rectangle([x0, y0, x1, y1], radius=16, fill=BLACK + (255,))
    clip = Image.new("L", (stomp3d.W * K, stomp3d.HT * K), 0)
    ImageDraw.Draw(clip).rounded_rectangle([x0 * K, y0 * K, x1 * K, y1 * K], radius=16 * K, fill=255)
    with pr.layer(mask=clip) as ld:
        ld.polygon([(x0, DIAG[0]), (x1, DIAG[1]), (x1, y1), (x0, y1)], fill=GREEN + (255,))
    d.rounded_rectangle([x0 + 3, y0 + 3, x1 - 3, y1 - 3], radius=14, outline=GREEN, width=2.0)

    # ---- the supply mark, the three names ----------------------------------------------------------------------
    pr.text((226, 55), "9V", SEMI, 18, PRINT)
    d.ellipse([247, 46, 265, 64], outline=PRINT, width=1.8)
    d.ellipse([253.5, 52.5, 258.5, 57.5], fill=PRINT)
    pr.text((277, 55), "+", SEMI, 20, PRINT)
    for x, t in zip(KNOB_X, ("COLOR", "RANGE", "RATE")):
        pr.text((x, NAME_Y), t, SEMI, 23, PRINT, track=1.6)
    pr.text((136, 236), "FLANGER", SEMI, 30, GREEN, track=1.2, bold=.6)
    pr.text((TOG[0] + 80, TOG[1] - 10), "FILTER", SEMI, 19, PRINT, track=.8)
    pr.text((TOG[0] + 80, TOG[1] + 11), "MATRIX", SEMI, 19, PRINT, track=.8)
    jetz_name(pr, 248, 300, 316)
    # ---- socket names up the sides, our mark at the foot ---------------------------------------------------------
    pr.text((68, 350), "FLANGED OUT", SEMI, 23, BLACK, track=.6, angle=90)
    pr.text((68, 478), "DRY OUT", SEMI, 21, BLACK, track=.8, angle=90)
    pr.text((419, 334), "INPUT", SEMI, 20, PRINT, track=.8, angle=90)
    pr.mark(gc_mark, 244, MARK_Y, 130, BLACK)

    # ---- our deck ------------------------------------------------------------------------------------------------
    dx0, dy0, dw, dh = DECK
    d.rounded_rectangle([dx0 + 12, dy0 + 12, dx0 + dw - 12, dy0 + dh - 12], radius=14, fill=DECK_PANEL + (255,))
    d.rounded_rectangle([dx0 + 17, dy0 + 17, dx0 + dw - 17, dy0 + dh - 17], radius=10, outline=(84, 134, 84), width=1.6)
    mid = dx0 + dw / 2
    pr.text((mid, 45), "OUR ADDITIONS", SEMI, 18, LIME, track=5)
    for sx in (-1, 1):
        d.line([(mid + sx * 104, 45), (mid + sx * 330, 45)], fill=(84, 134, 84), width=1.2)
    for c, names in enumerate((("RATE", "RANGE", "COLOR", "FILTER MATRIX"), ("MANUAL", "MIX", "STEREO", "ERA"),
                               ("SYNC", "DIVISION", "INVERT"), ("ENVELOPE", "LEVEL", "ENGAGE"))):
        for r, t in enumerate(names):
            pr.text((COLS[c], ROWS[r] + NAME_DY), t, SEMI, 19, PRINT, track=1.1)
    cx_, cy_, cw_, ch_ = CURVE
    sc.screen(cx_ + cw_ / 2, cy_ + ch_ / 2, cw_, ch_, (10, 18, 14), bezel=5, height=.05, metal=.6, rough=.35, radius=8)
    pr.text((cx_ + cw_ / 2, cy_ + ch_ + 20), "THE NOTCHES", SEMI, 18, LIME, track=3)

    skin.scene(sc, widgets, SEMI, window=(7, 10, 8), rim=(66, 82, 66), key=(38, 50, 42))
    sc.toggle("matrix sw", TOG[0], TOG[1], (-1, 1), 1.05)
    return sc


def build_more(widgets):
    sc = stomp3d.Scene(
        slabs=[dict(id="deck", rect=list(MORE_BOX), height=.40, radius=24, color=(122, 128, 120), finish="hammer", bevel=.09,
                    screws=[[204, 28], [1076, 28], [204, 600], [1076, 600]])],
        styles=styles())
    pr = sc.print
    d = pr.d
    x0, y0, w, h = MORE_BOX
    d.rounded_rectangle([x0 + 12, y0 + 12, x0 + w - 12, y0 + h - 12], radius=14, fill=DECK_PANEL + (255,))
    d.rounded_rectangle([x0 + 17, y0 + 17, x0 + w - 17, y0 + h - 17], radius=10, outline=(84, 134, 84), width=1.6)
    pr.text((640, 45), "MORE OF OURS", SEMI, 18, LIME, track=5)
    text = (("LOW KEEP", "Lows under this frequency stay unflanged: for bass and drums."),
            ("DRIVE", "How hard the input stage is pushed."),
            ("TONE", "Darker to the left, brighter to the right."),
            ("MATRIX GLIDE", "How smoothly a hand-set sweep moves in Filter Matrix."))
    for r, (name, line) in enumerate(text):
        pr.text((MORE_X, ROWS[r] + NAME_DY), name, SEMI, 19, PRINT, track=1.1)
        pr.text((MORE_TEXT_X, ROWS[r] + 8), line, SEMI, 22, PRINT, anchor="lm", track=.6)
        if r:
            d.line([(MORE_TEXT_X, ROWS[r] - 58), (1030, ROWS[r] - 58)], fill=(60, 96, 62), width=1.2)
    pr.mark(gc_mark, 960, 560, 110, LIME)
    skin.scene(sc, widgets, SEMI, window=(7, 10, 8), rim=(66, 82, 66), key=(38, 50, 42))
    return sc
