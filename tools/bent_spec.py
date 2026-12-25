"""bent_spec.py - Jetz's BENT page: what goes on the kerosene board (drawn by tools/bent_board.py, the family's shared
board; this file only says what is on this plugin's board).

The board is the flanger's workings: the bucket chip, the clock that drives it, the op-amps and the three trimmers.
The bends:
  CLOCK LEAK   the clock trace laid against the audio     -> a whistle that follows the sweep
  STARVE       a pot in series with the supply            -> no headroom, lopsided crunch
  LIMIT OFF    the feedback limit trimmer wound out       -> Color goes past whistling
  DIVIDE       a flip-flop that halves the clock again    -> gritty stepped buckets
  AUDIO CLOCK  the input wired into the clock             -> the delay shakes with the signal
  WOBBLE       a loose LFO capacitor                      -> the sweep wanders
  WIRING       STOCK / CROSS (left and right swap feedback) / ZERO (the dry path delayed too: through zero)
  BEND         the toggle that switches all of it in (down = the stock pedal)
Kerosene (deep green-black, pale lime print) solder mask, a paper plane in the copper, REV GC-126.

Q-Links in COLUMNS (the house direction): the shared bent_board.py draws two rows of four panels, so this file
registers a two-column layout at run time (as other plugins of the family do); bent_board.py stays byte-identical.
"""
import math

from PIL import Image, ImageDraw

import bent_board as bb

# ---- kerosene mask and paper plane mascot, registered at run time ----------------------------------------------
bb.MASKS["kerosene"] = dict(sub=(12, 34, 26), pour=(26, 66, 48), hi=(36, 84, 60), hi2=(58, 112, 80), hatch=(60, 108, 76),
                            panel=(8, 22, 16), line=(214, 240, 190), dim=(190, 218, 170), edge=(4, 14, 10), bevel=(96, 148, 104))

_mascot = bb.mascot_mask


def _mascot_mask(kind, x, y, s=1.0):
    if kind != "paperplane":
        return _mascot(kind, x, y, s)
    m = Image.new("L", (bb.W * bb.K, bb.H * bb.K), 0)
    d = ImageDraw.Draw(m)
    poly = lambda pts: d.polygon([(bb.P(x + px * s), bb.P(y + py * s)) for px, py in pts], fill=255)  # noqa: E731
    poly([(200, 0), (0, 66), (62, 96)])                 # the near wing
    poly([(200, 0), (72, 102), (132, 164)])             # the far wing
    poly([(200, 0), (64, 104), (70, 150), (90, 118)])   # the keel fold
    for k in range(3):                                  # its wake
        x0, y0 = 40 - 20 * k, 150 + 18 * k
        poly([(x0, y0), (x0 - 30, y0 + 22), (x0 - 26, y0 + 26), (x0 + 4, y0 + 4)])
    return m, [], []


bb.mascot_mask = _mascot_mask

# ---- the two-column layout --------------------------------------------------------------------------------------
COL_X = (40, 962)                 # left / right column of panels
ROW_Y = (44, 186, 328, 470)       # the four panels of a column, top to bottom


def _slot_box(row, col):
    """row 0 = the left column (spec "top"), row 1 = the right column (spec "bottom"); col = place, top to bottom."""
    return COL_X[row], ROW_Y[col], bb.SLOT_W, bb.SLOT_H


def _qlink_rects():
    return ["%d %d %d %d" % (x - 6, ROW_Y[0] - 6, bb.SLOT_W + 12, ROW_Y[3] + bb.SLOT_H - ROW_Y[0] + 12) for x in COL_X]


_layout = bb.control_layout


def _control_layout(ctl, row, col):
    out = _layout(ctl, row, col)
    for wd in out:
        if wd["kind"] == "bseg":                                  # the shared board's 40 px segments: finger size
            wd.update(y=wd["y"] - 4, h=48)
    return out


bb.control_layout = _control_layout
bb.slot_box = _slot_box
bb.qlink_rects = _qlink_rects
bb.SLOT_X = list(COL_X)


def qlink_columns(spec):
    return [[c["param"] for c in spec["top"]], [c["param"] for c in spec["bottom"]]]


LPAD = bb.SLOT_W + 14
RPAD = -14


def lpad(k):
    return (COL_X[0] + LPAD, ROW_Y[k] + bb.SLOT_H + 14)


def rpad(k):
    return (COL_X[1] + RPAD, ROW_Y[k] - 14)


# ---- the parts ----------------------------------------------------------------------------------------------------
BBD = (640, 232)


def parts(d, lyr):
    _ = lyr
    bb.dip(d, BBD[0], BBD[1], 14, 190, 70, ("BUCKETS", "1024"))
    bb.dip(d, 470, 150, 8, 92, 44, ("LFO",))
    bb.dip(d, 804, 150, 16, 104, 44, ("CLOCK",))
    bb.dip(d, 470, 300, 8, 92, 44, ("072",))
    for k, (t, x) in enumerate((("BIAS", 560), ("CLOCK", 640), ("LIMIT", 720))):
        bb.trimpot(d, x, 346, 28, 30 + 40 * k)
        bb.silk_text(d, (x - 20, 368), t, 13)
    for k, t in enumerate(("39n", "47n", "680p", "220n")):
        x = 440 + k * 74
        bb.film_box(d, x, 410, 50, 22, t)
    bb.electrolytic(d, 868, 300, 17, "100u")
    bb.resistor(d, 800, 904, 368)
    bb.silk_text(d, (826, 382), "R24 10k", 13)
    bb.pot(d, 420, 524, 24, "STARVE")
    bb.crystal(d, 868, 196, "560 kHz")


SPEC = dict(
    mask="kerosene",
    title="JETZ",
    rev="REV GC-126",
    mascot=("paperplane", 750, 440, 0.47),
    seed=126,
    top=[
        dict(kind="knob", param="Clock Leak", name="Clock Leak", pad_dx=LPAD, to=(752, 150),
             path=[lpad(0), (380, lpad(0)[1]), (398, 84), (720, 84), (736, 100), (750, 140)]),
        dict(kind="knob", param="Starve", name="Starve", pad_dx=LPAD, to=(420, 500),
             path=[lpad(1), (368, lpad(1)[1]), (384, 270), (384, 470), (400, 490)]),
        dict(kind="knob", param="Limit Off", name="Limit Off", pad_dx=LPAD, to=(720, 346),
             path=[lpad(2), (380, lpad(2)[1]), (396, 376), (690, 376), (706, 360)]),
        dict(kind="knob", param="Divide", name="Divide", pad_dx=LPAD, to=(470, 504),
             path=bb.route_hv(lpad(3), (500, 490))),
    ],
    bottom=[
        dict(kind="knob", param="Audio Clock", name="Audio Clock", pad_dx=RPAD, to=(856, 160),
             path=[rpad(0), (930, rpad(0)[1]), (916, 160), (860, 160)]),
        dict(kind="knob", param="Wobble", name="Wobble", pad_dx=RPAD, to=(868, 300),
             path=[rpad(1), (930, rpad(1)[1]), (916, 270), (900, 300)]),
        dict(kind="seg", param="Wiring", name="Wiring", options=["STOCK", "CROSS", "ZERO"]),
        dict(kind="toggle", param="Bend", name="BEND"),
    ],
    traces=[
        [(518, 150), (570, 150), (590, 170), (590, 196)],
        [(750, 170), (710, 170), (690, 190), (690, 196)],
        [(470, 176), (470, 274)],
        [(518, 300), (540, 300), (560, 280), (560, 268)],
        [(720, 268), (720, 320)],
        [(442, 520), (480, 520), (496, 540)],
    ],
    parts=parts,
    tape=[(590, 176, 46, 14, -20, 5), (846, 344, 42, 13, 70, 6)],
    wires=[
        ((446, 140), (500, 60), (700, 70), (772, 128), (236, 236, 236)),
        ((690, 268), (760, 330), (520, 330), (470, 328), (240, 200, 40)),
        ((868, 318), (880, 420), (760, 440), (660, 410), (60, 160, 236)),
    ],
    leads=[((384, 440), (428, 318), 250, 70, (220, 40, 40), 60)],
    glue=[(596, 196, 17, 12)],
    kapton=[(804, 182, 40, 16, 16, 21)],
    sticker=(588, 486),
    notes=[
        (470, 40, "let it whistle", 19, -2),
        (730, 40, "shout at the clock", 19, 2),
        (590, 434, "loose cap", 19, -3),
        (748, 340, "no limit", 19, 4),
        (444, 452, "half speed", 19, -3),
        (842, 232, "wobbly", 20, -5),
        (852, 452, "fold it,", 18, -6),
        (858, 476, "throw it", 18, -6),
    ],
    arrows=[],
    skulls=[(350, 60, 10)],
    stars=[(930, 340), (352, 600), (920, 600)],
    tag=(560, 520),
    legend=(560, 560),
)

PRODUCT = "Jetz"
TABS = ["PEDAL", "MORE", "BENT"]
ACTIVE = 2
DEMO = {"Clock Leak": (0.3, "30 %"), "Starve": (0.55, "55 %"), "Limit Off": (0.4, "40 %"), "Divide": (0.0, "Off"),
        "Audio Clock": (0.25, "25 %"), "Wobble": (0.45, "45 %"), "Wiring": (1, ""), "Bend": (1, "")}
