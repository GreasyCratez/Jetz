"""wordmark.py - "jetz" in our own heavy round stencil letters: whole filled shapes, cut by hairlines. No font file.
MIT, (c) 2026 GreasyCratez."""
from PIL import Image, ImageChops, ImageDraw

# design box 360 x 168; x-height band y 40..124, ascender 6, descender 164
BOX = (372, 168)
S = 8


def mask(width):
    """The word as an "L" mask `width` px wide."""
    W, H = BOX
    m = Image.new("L", (W * S, H * S), 0)
    X = 9
    d = ImageDraw.Draw(m)
    r = lambda a, b, c, e, fill=255: d.rectangle([(a + X) * S, b * S, (c + X) * S, e * S], fill=fill)  # noqa: E731
    ell = lambda cx, cy, rx, ry, fill=255: d.ellipse([(cx + X - rx) * S, (cy - ry) * S, (cx + X + rx) * S, (cy + ry) * S], fill=fill)  # noqa: E731
    poly = lambda pts, fill=255: d.polygon([((x + X) * S, y * S) for x, y in pts], fill=fill)  # noqa: E731
    pie = lambda cx, cy, rad, a0, a1, fill=255: d.pieslice([(cx + X - rad) * S, (cy - rad) * S, (cx + X + rad) * S, (cy + rad) * S], a0, a1, fill=fill)  # noqa: E731

    # j: round dot, straight stem, a full half-round hook
    ell(60, 19, 20, 18)
    pie(38, 122, 43, 0, 180)
    ell(38, 122, 8, 8, 0)
    r(-10, 100, 38, 122, 0)
    r(43, 40, 81, 123)
    # e: a whole disc with a half-moon eye and a bite out of the lower right
    cx = 134
    ell(cx, 82, 48, 43)
    pie(cx, 78, 19, 180, 360, 0)
    poly([(cx + 2, 90), (cx + 52, 82), (cx + 52, 104), (cx + 16, 99)], 0)
    # t: a fat stem with a domed head, a round-ended crossbar, a foot that rolls out to the right
    r(214, 24, 248, 97)
    pie(231, 25, 17, 180, 360)
    r(204, 42, 249, 68)
    pie(204, 55, 13, 90, 270)
    pie(249, 55, 13, 270, 450)
    pie(248, 90, 34, 90, 180)
    r(247, 99, 254, 124)
    pie(253, 111.5, 12.5, 270, 450)
    # z: two round-ended bars and a heavy slant
    r(276, 40, 354, 70)
    pie(354, 55, 1, 0, 360)
    poly([(316, 66), (356, 66), (310, 100), (270, 100)])
    r(268, 96, 342, 125)
    pie(342, 110.5, 14.5, 270, 450)
    pie(276, 55, 15, 90, 270)

    # the stencil cuts: one hairline through the middle, short ones where the strokes meet
    r(0, 80.5, W, 83.5, 0)
    r(43, 99, 81, 101.5, 0)
    r(206, 40.5, 256, 43.5, 0)
    r(214, 68, 248, 71, 0)
    return m.resize((int(round(width)), int(round(width * H / W * 1.08))), Image.LANCZOS)
