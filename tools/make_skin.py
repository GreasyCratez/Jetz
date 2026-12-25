#!/usr/bin/env python3
"""Jetz skin: writes Plugin Skins (TUI.json, Q-Links.json, every PNG) from code, plus screen previews.

  PEDAL   the pedal (COLOR, RANGE, RATE, the FILTER MATRIX toggle, footswitch) and our deck: four Q-Link columns.
  MORE    Low Keep, Drive, Tone, Matrix Glide: one Q-Link column.
  BENT    the circuit-bent board (tools/bent_board.py + tools/bent_spec.py), two Q-Link columns.

Usage:  make_skin.py <build/params.json> <out skins dir> [--preview <dir>] [--scene <dir> [--page more]]
MIT, (c) 2026 GreasyCratez.
"""
import argparse
import json
import math
import os
import shutil
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
from gen_ui import (Obj, obj, dump_json, entry, component_definition, action, knob_filmstrip_data,  # noqa: E402
                    button_data, knob_overlay_data, overlay_component)
import bent_board  # noqa: E402
import bent_spec   # noqa: E402
import face3d as F  # noqa: E402
import stomp3d     # noqa: E402
import skin        # noqa: E402

CHASSIS = os.path.join(HERE, "chassis")
CH = None
FONT_SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
VALUE_COL = (206, 240, 170)
W, HT, SS = 1280, 628, 4

PARAMS = ["Level", "Color", "Range", "Rate", "Matrix", "Engage", "Manual", "Mix", "Stereo", "Era", "Sync", "Division",
          "Invert", "Low Keep", "Drive", "Tone", "Envelope", "Glide", "Clock Leak", "Starve", "Limit Off", "Divide",
          "Audio Clock", "Wobble", "Wiring", "Bend"]
P = {n: i for i, n in enumerate(PARAMS)}
CHOICES = {"Era": ["'76", "Deluxe", "18V"], "Division": ["8 bar", "4 bar", "2 bar", "1 bar", "1/2", "1/4D", "1/4", "1/8D", "1/8", "1/16"],
           "Wiring": ["STOCK", "CROSS", "ZERO"]}
BOOLS = ["Matrix", "Engage", "Sync", "Invert", "Bend"]

# Q-Link columns of the PEDAL page, top to bottom (column A = the most played), and of MORE
COLUMNS = [["Rate", "Range", "Color", "Matrix"], ["Manual", "Mix", "Stereo", "Era"],
           ["Sync", "Division", "Invert"], ["Envelope", "Level", "Engage"]]
MORE_COLUMNS = [["Low Keep", "Drive", "Tone", "Glide"]]

DEMO = {"Level": 0.667, "Color": 0.45, "Range": 0.70, "Rate": 0.35, "Matrix": 0, "Engage": 1, "Manual": 0.5, "Mix": 1.0,
        "Stereo": 0.0, "Era": 0.5, "Sync": 0, "Division": 3 / 9, "Invert": 0, "Envelope": 0.5, "Low Keep": 0.0, "Drive": 0.2,
        "Tone": 0.5, "Glide": 0.2}
DEMO_TEXT = {"Level": "+0.0 dB", "Color": "4.5", "Range": "7.0", "Rate": "0.32 Hz", "Manual": "Centre", "Mix": "100 %",
             "Stereo": "0 deg", "Era": "Deluxe", "Division": "1 bar", "Envelope": "Off", "Low Keep": "Off", "Drive": "20 %",
             "Tone": "Flat", "Glide": "20 %"}
CURVE_FRAMES, MARK_FRAMES = 41, 41


def H(name):
    return "Parameter %d" % P[name]


def font(size):
    return ImageFont.truetype(FONT_SEMI, size)


# ------------------------------------------------------------------------------------------------------------------
# Live pictures
# ------------------------------------------------------------------------------------------------------------------
def comb_strip(w, h):
    """The pedal's response (dry + wet) over 60 Hz .. 6 kHz, one frame per RANGE position, hand-set (the same delay law
    as src/jetz_engine.h, Deluxe: 0.2 .. 8.8 ms)."""
    strip = Image.new("RGBA", (w, h * CURVE_FRAMES), (0, 0, 0, 0))
    for f in range(CURVE_FRAMES):
        tau = .0088 * (.0002 / .0088) ** (f / (CURVE_FRAMES - 1))
        im = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        for hz in (100, 1000):
            x = (4 + (w - 8) * math.log(hz / 60) / math.log(100)) * SS
            d.line([(x, 4 * SS), (x, (h - 4) * SS)], fill=(130, 180, 130, 60), width=SS)
        n = w * 3
        pts = []
        for i in range(n):
            hz = 60 * 100 ** (i / (n - 1))
            a = math.tau * hz * tau
            mag = math.hypot(1 + .9 * math.cos(a), .9 * math.sin(a)) / 1.9
            db = max(-24.0, 20 * math.log10(mag + 1e-9))
            pts.append(((4 + (w - 8) * i / (n - 1)) * SS, (8 + (h - 26) * -db / 24) * SS))
        d.polygon(pts + [((w - 4) * SS, (h - 14) * SS), (4 * SS, (h - 14) * SS)], fill=(96, 190, 90, 70))
        d.line(pts, fill=(206, 244, 178, 255), width=2 * SS, joint="curve")
        strip.paste(im.resize((w, h), Image.LANCZOS), (0, f * h))
    return strip


def marker_strip(w, h):
    """MANUAL: a paper-plane pointer under the comb, centre = where the real pedal sits."""
    strip = Image.new("RGBA", (w, h * MARK_FRAMES), (0, 0, 0, 0))
    for f in range(MARK_FRAMES):
        im = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        d.line([(w * SS / 2, 2 * SS), (w * SS / 2, (h - 2) * SS)], fill=(130, 180, 130, 160), width=SS)
        x = (10 + (w - 20) * f / (MARK_FRAMES - 1)) * SS
        d.polygon([(x, 0), (x - 8 * SS, (h - 1) * SS), (x, (h - 4) * SS), (x + 8 * SS, (h - 1) * SS)], fill=(236, 250, 214, 255))
        strip.paste(im.resize((w, h), Image.LANCZOS), (0, f * h))
    return strip


# ------------------------------------------------------------------------------------------------------------------
# Layout table (FLAT page positions; tools/face3d.py builds the 3D scenes from it)
# ------------------------------------------------------------------------------------------------------------------
def deck_knob(wg, p, cx, cy, ident=None):
    w = dict(kind="knob", param=p, cx=cx, cy=cy, wy=cy + F.WIN_DY, size=F.DECK_KNOB, style="deck", ww=F.WIN_W, wh=F.WIN_H)
    if ident:
        w["id"] = ident
    wg.append(w)


def face_widgets():
    wg = []
    for p, x in zip(("Color", "Range", "Rate"), F.KNOB_X):
        wg.append(dict(kind="knob", param=p, cx=x, cy=F.KNOB_Y, wy=None, size=F.CASE_KNOB, style="case"))
    wg.append(dict(kind="led", param="Engage", cx=F.LED[0], cy=F.LED[1], r=9.5, colors=[(255, 60, 40)], off=(74, 16, 16),
                   strip="led_engage.png", frames=2))
    wg.append(dict(kind="stomp", param="Engage", cx=F.FOOT[0], cy=F.FOOT[1], size=78))

    def key(p, c, r, off, on, ident=None, lit=(186, 240, 130)):
        w = dict(kind="button", param=p, cx=F.COLS[c], cy=F.ROWS[r], w=96, h=48, sizes=[19], text=off, text_on=on, lit=lit,
                 ink=(240, 244, 230), ink_on=(10, 20, 8), off="key_%s_off.png" % p.lower(), on="key_%s_on.png" % p.lower(), pad=10, pad_y=12)
        if ident:
            w["id"] = ident
        wg.append(w)

    deck_knob(wg, "Rate", F.COLS[0], F.ROWS[0], "deck rate")
    deck_knob(wg, "Range", F.COLS[0], F.ROWS[1], "deck range")
    deck_knob(wg, "Color", F.COLS[0], F.ROWS[2], "deck color")
    key("Matrix", 0, 3, "SWEEP", "MATRIX", "deck matrix")
    for r, p in enumerate(("Manual", "Mix", "Stereo", "Era")):
        deck_knob(wg, p, F.COLS[1], F.ROWS[r])
    key("Sync", 2, 0, "FREE", "SYNC")
    deck_knob(wg, "Division", F.COLS[2], F.ROWS[1])
    key("Invert", 2, 2, "NORMAL", "INVERT")
    deck_knob(wg, "Envelope", F.COLS[3], F.ROWS[0])
    deck_knob(wg, "Level", F.COLS[3], F.ROWS[1])
    key("Engage", 3, 2, "OFF", "ON", "deck engage", lit=(255, 110, 84))
    return wg


def more_widgets():
    wg = []
    for r, p in enumerate(MORE_COLUMNS[0]):
        deck_knob(wg, p, F.MORE_X, F.ROWS[r])
    return wg


def extra_widgets():
    """The live parts that are ours to place: the toggle picture on the pedal, its touch areas, the two pictures."""
    out = []
    frames, _, box = CH.patch("tog", "matrix sw")
    out.append(dict(kind="swimg", param="Matrix", box=box, strip="tog_matrix.png", frames=2, film=frames))
    out.append(dict(kind="hot", param="Matrix", idx=0, n=2, box=CH.rect(F.TOG[0] - 54, F.TOG[1] - 32, 54, 64)))
    out.append(dict(kind="hot", param="Matrix", idx=1, n=2, box=CH.rect(F.TOG[0], F.TOG[1] - 32, 118, 64)))
    x, y, w, h = F.CURVE
    out.append(dict(kind="curve", param="Range", box=CH.rect(x + 2, y + 2, w - 4, h - 16), strip="comb.png", frames=CURVE_FRAMES))
    x, y, w, h = F.MARKER
    out.append(dict(kind="curve", param="Manual", box=CH.rect(x + 2, y, w - 4, h), strip="marker.png", frames=MARK_FRAMES, name="manual marker"))
    return out


# ------------------------------------------------------------------------------------------------------------------
# TUI
# ------------------------------------------------------------------------------------------------------------------
R = "%d %d %d %d"
BGC = "ff121214"


def value_label(colour, height=22.0):
    return skin._label(colour, height)


def film_image(image, frames):
    return obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", image), ("numFrames", frames), ("handleName", "Data"))


def column_rect(deck, params):
    """A Q-Link frame round one deck column."""
    b = [w.get("cell") or w["box"] for w in deck if w["param"] in params]
    x0, y0 = min(v[0] for v in b) - 1, min(v[1] for v in b) - 4
    x1, y1 = max(v[0] + v[2] for v in b) + 1, max(v[1] + v[3] for v in b) + 2
    return "%d %d %d %d" % (x0, y0, x1 - x0, y1 - y0)


def build_tui(face, more, extra, cell_defs, CM):
    defs = list(cell_defs.items())
    defs.append(("knob overlay", overlay_component("KnobOverlay", knob_overlay_data(False), BGC)))
    children = []
    # pictures first, then the controls, then the touch areas
    for w in extra:
        p = w["param"]
        remap = [("Data", H(p))]
        if w["kind"] == "swimg":
            children.append(entry(p + " switch", "Image", film_image(w["strip"], w["frames"]), R % tuple(w["box"]), "No", "Hide", "Always", remap=remap))
        elif w["kind"] == "curve":
            children.append(entry(w.get("name", "comb picture"), "Image", film_image(w["strip"], w["frames"]), R % tuple(w["box"]), "No", "Hide", "Always", remap=remap))
    order = {"led": 0, "knob": 1, "button": 2, "stomp": 3}
    for w in sorted(face, key=lambda w_: order[w_["kind"]]):
        children.append(skin.entry_for(w, H, [("Data", H(w["param"]))]))
    for w in extra:
        if w["kind"] == "hot":
            children.append(entry("%s hot %d" % (w["param"], w["idx"]), "Button", button_data("clear.png", "clear.png", w["idx"], w["n"]),
                                  R % tuple(w["box"]), "No", "Hide", "Always", remap=[("Data", H(w["param"]))]))
    deck = [w for w in face if w["cx"] > F.DECK[0]]
    rects = [column_rect(deck, c) for c in COLUMNS]
    mrects = [skin.qrect(more, c, pad=8, ch=CM, side=6) for c in MORE_COLUMNS]
    tabs = [obj(("version", 1), ("tabName", "PEDAL"), ("fnKeyIndex", 0), ("fnKeySubIndex", 0),
                ("componentDefinition", component_definition([], children, BGC, bg_image="bg_pedal.png")),
                ("qlinkBoundsData", rects))]
    mchildren = [skin.entry_for(w, H, [("Data", H(w["param"]))]) for w in more]
    tabs.append(obj(("version", 1), ("tabName", "MORE"), ("fnKeyIndex", 1), ("fnKeySubIndex", 0),
                    ("componentDefinition", component_definition([], mchildren, BGC, bg_image="bg_more.png")),
                    ("qlinkBoundsData", mrects)))
    bdefs, bchildren, brects = bent_board.tui_page(bent_spec.SPEC, H)
    defs.extend(bdefs.items())
    tabs.append(obj(("version", 1), ("tabName", "BENT"), ("fnKeyIndex", 2), ("fnKeySubIndex", 0),
                    ("componentDefinition", component_definition([], bchildren, BGC, bg_image="bg_bent.png")),
                    ("qlinkBoundsData", brects)))
    replacements = [obj(("key", H(n)), ("value", list(c))) for n, c in CHOICES.items()]
    replacements += [obj(("key", H(n)), ("value", ["Off", "On"])) for n in BOOLS]
    page = obj(("version", 1),
               ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                            ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs]))),
               ("replacementStrings", replacements),
               ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("tabs", tabs))
    return obj(("pageData", page)), rects, mrects


def build_qlinks():
    def qmap(cols):
        m = {}
        for c, params in enumerate(cols):
            for r, p in enumerate(params):
                m[13 + c - 4 * r] = P[p]
        return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))

    entries = [obj(("Tab", 1), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap(COLUMNS))),
               obj(("Tab", 2), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap(MORE_COLUMNS))),
               obj(("Tab", 3), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap(bent_spec.qlink_columns(bent_spec.SPEC))))]
    return obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("Screen Mode Q-Links", obj(("version", 4), ("map", entries))),
               ("Program Mode Q-Links", qmap(COLUMNS)))


# ------------------------------------------------------------------------------------------------------------------
def norm_of(p):
    return float(DEMO.get(p, 0))


def render_preview(bg, face, extra, assets, qrect=None, demo=None):
    norm = (lambda p: float(demo.get(p, DEMO.get(p, 0)))) if demo else norm_of
    text = dict(DEMO_TEXT)
    im = bg.convert("RGBA")
    fr = lambda s, v, n: stomp3d.frame(s, int(round(v * (n - 1))), n)  # noqa: E731
    for w in extra:
        v = norm(w["param"])
        if w["kind"] in ("swimg", "curve"):
            im.alpha_composite(fr(assets[w["strip"]], v, w["frames"]), tuple(w["box"][:2]))
    for w in face:
        skin.preview(im, w, assets, norm, text.get(w["param"], ""), font(20), VALUE_COL)
    if qrect:
        d = ImageDraw.Draw(im)
        x, y, w_, h = map(int, qrect.split())
        d.rounded_rectangle([x, y, x + w_, y + h], radius=10, outline=(255, 162, 26, 255), width=3)
    return im


def check_params(params_json):
    with open(params_json, encoding="utf-8") as f:
        params = json.load(f)["params"]
    names = [p["name"] for p in params]
    if names != PARAMS:
        sys.exit("make_skin: the plugin's parameters are %s, the skin expects %s" % (names, PARAMS))
    for p in params:
        if p["name"] in CHOICES and p.get("choices") and p["choices"] != CHOICES[p["name"]]:
            sys.exit("make_skin: choices of %s differ: %s" % (p["name"], p["choices"]))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    ap.add_argument("--scene", help="only write a 3D scene for tools/stomp3d/bake.py into this folder")
    ap.add_argument("--page", default="", help='"more" = the second baked page')
    a = ap.parse_args()
    check_params(a.params)
    if a.scene:
        (F.build_more(more_widgets()) if a.page == "more" else F.build(face_widgets())).export(a.scene)
        return
    global CH
    CM = stomp3d.Chassis(CHASSIS + "_more")
    CH = stomp3d.Chassis(CHASSIS)
    face = skin.place(CH, face_widgets())
    more = skin.place(CM, more_widgets())
    extra = extra_widgets()
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    assets = {}

    def save(name, im):
        assets[name] = im
        im.save(os.path.join(a.out, name), optimize=True)

    pointers = {"case": dict(color=(244, 244, 236), width=5.0, edge=(0, 0, 0, 190)),
                "deck": dict(color=(14, 22, 14), width=4.4, edge=(255, 255, 255, 150))}
    skin.save_parts(CH, face, save, pointers, FONT_SEMI)
    for w in more:                                       # the same knob style: its strip is rendered on each page
        w["strip"] = "more_" + w["strip"]
    skin.save_parts(CM, more, save, pointers, FONT_SEMI)
    for w in extra:
        if w["kind"] == "swimg":
            save(w["strip"], w["film"])
        elif w["kind"] == "curve":
            save(w["strip"], (marker_strip if w["strip"] == "marker.png" else comb_strip)(*w["box"][2:]))
    bg = CH.background()
    bg.convert("RGB").save(os.path.join(a.out, "bg_pedal.png"), optimize=True)
    bg_more = CM.background()
    bg_more.convert("RGB").save(os.path.join(a.out, "bg_more.png"), optimize=True)
    bg_bent = bent_board.render_page(bent_spec.SPEC)
    bg_bent.save(os.path.join(a.out, "bg_bent.png"), optimize=True)
    for n, im in bent_board.make_assets(bent_spec.SPEC).items():
        save(n, im)

    cell_defs = dict(skin.defs(face + more, VALUE_COL))
    tui, rects, mrects = build_tui(face, more, extra, cell_defs, CM)
    with open(os.path.join(a.out, "TUI.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(tui) + "\n")
    with open(os.path.join(a.out, "Q-Links.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(build_qlinks()) + "\n")

    if a.preview:
        os.makedirs(a.preview, exist_ok=True)
        for name, q, demo in (("PEDAL (clean)", None, None), ("PEDAL", rects[0], None),
                              ("PEDAL (matrix, off)", rects[2], {"Matrix": 1, "Engage": 0, "Sync": 1, "Invert": 1, "Color": 1.0,
                                                                "Range": 0.3, "Rate": 0.0, "Manual": 0.85})):
            render_preview(bg, face, extra, assets, q, demo).convert("RGB").save(os.path.join(a.preview, "Jetz - %s.png" % name))
        render_preview(bg_more, more, [], assets, mrects[0]).convert("RGB").save(os.path.join(a.preview, "Jetz - MORE.png"))
        bent_board.page_with_widgets(bg_bent, bent_spec.SPEC, assets, bent_spec.DEMO).convert("RGB").save(
            os.path.join(a.preview, "Jetz - BENT.png"))
    total = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out))
    print("make_skin: %d files, %.1f KB" % (len(os.listdir(a.out)), total / 1024))


if __name__ == "__main__":
    main()
