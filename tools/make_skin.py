"""make_skin.py - Tribal Samplez's touch screen: live knobs, keys, lamps and digits over the baked panels.

    python tools/make_skin.py build/params.json skins --preview docs/skin-preview

The pages are 3D plates baked once with Blender (tools/bake.py -> tools/chassis/, checked in), each with its keys and lamps dark, lit and
"playing". This script needs only Pillow. It cuts the live parts out of the plates and writes skins/ (TUI.json, Q-Links.json, PNGs):

  knobs      the plate holds the knob; one film strip holds its white wedge
  dial       a film strip of the finger dip going round
  digits     three film strips on display parameters the engine sets; the small black window is a Label on the read-out parameter
  lamps      film strips cut from the plates, on the parameter they show
  step keys  a film strip (dark, lit, playing, soft) on the step's lamp, and over it a transparent button on its tap parameter
  faders     sixteen sliders straight above the sixteen keys
  grid       one two-picture button per cell, all with the same two pictures; under each row a film strip with the running light

PADS is painted here (no Blender): a tile a sound, its pad, and Reset All; no Q-Links.
PANEL, GRID and MIX read in vertical Q-Link columns; the fader pages in rows of four, like the faders lie.
"""
import argparse
import json
import os
import sys
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter

here = Path(__file__).resolve().parent
sdk = Path(os.getenv("MPC_SDK", here.parents[2]))
sys.path.insert(0, str(sdk / "tools"))
from gen_ui import (  # noqa: E402
    HIT_IMAGE, Obj, obj, entry, component_definition as comp, action, knob_filmstrip_data, overlay_component, knob_overlay_data, dump_json,
    button_data, hit_button)
import art  # noqa: E402
import gc_mark  # noqa: E402,F401  (the Greasy.wtf mark is stamped by panel_paint.py)
import panel  # noqa: E402
import panel_geom as G  # noqa: E402
import panel_paint  # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument("params", type=Path)
ap.add_argument("out", type=Path)
ap.add_argument("--preview", type=Path, required=True)
args = ap.parse_args()
for path in (args.out, args.preview):
    path.mkdir(parents=True, exist_ok=True)
for old in list(args.out.glob("*")) + list(args.preview.glob("*.png")):
    if old.is_file():
        old.unlink()

P = json.loads(args.params.read_text(encoding="utf-8"))["params"]
Q = panel.params
ID = panel.ID
assert len(P) == len(Q) and all(p["name"] == q["name"] for p, q in zip(P, Q)), "panel.py and build/params.json disagree"
CHASSIS = here / "chassis"
DIAL = json.loads((CHASSIS / "dial.json").read_text(encoding="utf-8"))
BOX = {"knob": 76, "small": 76, "mini": 58}
FRAMES = 101
RED, INK, WHITE, FOCUS = (255, 84, 90), (10, 10, 12), (246, 246, 244), (255, 60, 70)

# ---- what the pictures in docs/ show where the engine fills in: the first pattern, playing -------------------------------------------
FACT = json.loads((here / "preview_state.json").read_text(encoding="utf-8")) if (here / "preview_state.json").exists() else {}
SHOW = {k: v for k, v in FACT.items()}


def value_of(pid):
    """The parameter's place in its range, 0 to 1."""
    q = Q[ID[pid]]
    if pid in SHOW:
        return (SHOW[pid] - q["lo"]) / float(q["hi"] - q["lo"])
    return P[ID[pid]]["default"]


def index_of(pid):
    q = Q[ID[pid]]
    return int(round(value_of(pid) * (q["hi"] - q["lo"])))


def handle(pid):
    return "Parameter %d" % ID[pid]


def rect(*v):
    return " ".join(str(int(round(x))) for x in v)


def argb(c):
    return "ff%02x%02x%02x" % tuple(c)


assets, defs, tabs, links, touch, placed = {}, {}, [], [], [], set()
defs["knob overlay"] = overlay_component("KnobOverlay", knob_overlay_data(False), "ff1c1d20")
defs["bipolar overlay"] = overlay_component("KnobOverlay", knob_overlay_data(True), "ff1c1d20")
assets[HIT_IMAGE] = Image.new("RGBA", (8, 8))
plates = {}


def plate(page, state):
    if (page, state) not in plates:
        plates[page, state] = Image.open(CHASSIS / ("plate_%s_%s.png" % (G.slug(page), state))).convert("RGBA")
        assert plates[page, state].size == (G.W, G.H)
    return plates[page, state]


def asset(name, make):
    if name not in assets:
        assets[name] = make()
    return name


def acts(over, qlink=True):
    a = [action("Mouse Down", "Q-Link", "Data", "")] if qlink else []
    return a + [action("Double Click", "Show Overlay", "Data", over), action("Enter Pressed", "Show Overlay", "Data", over)]


def label(size, col, just="horizontallyCentred"):
    return obj(("version", 1),
               ("textStyle", obj(("version", 1),
                                 ("font", obj(("version", 1), ("name", "Titillium Web"), ("style", "SemiBold"), ("height", float(size)))),
                                 ("colour", argb(col)), ("justification", just + " verticallyCentred"), ("case", "Original"))),
               ("type", "Value"), ("handleName", "Data"))


def focus(w, h):
    return entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "12ffffff"), ("outlineColour", argb(FOCUS)), ("backgroundInset", 1.0),
                                       ("outlineThickness", 2.0)), rect(0, 0, w, h), "No", "Show", "WhenFocussed")


def film(file, n):
    return Obj([("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", file), ("numFrames", n), ("handleName", "Data")])


def frame_of(file, n, f):
    im = assets[file]
    h = im.height // n
    return im.crop((0, f * h, im.width, (f + 1) * h))


def touched(pid, q):
    touch.append((len(tabs), Q[ID[pid]]["name"], *q))
    placed.add(pid)


def lamp(pid, file, n, x, y, show=None):
    im = assets[file]
    kids.append(entry(pid, "Image", film(file, n), rect(x, y, im.width, im.height // n), "No", "Show", "Always", remap=[("Data", handle(pid))]))
    fg.alpha_composite(frame_of(file, n, index_of(pid) if show is None else show), (x, y))


def hit(pid, q, k=1, n=1):
    kids.append(hit_button(Q[ID[pid]]["name"], k, n, rect(q[0], q[1], q[2] - q[0], q[3] - q[1]), remap=[("Data", handle(pid))]))
    touched(pid, q)


def lit_key(page, crop, key, state="lit"):
    """The page inside crop with one key lit: the lit plate shows only on and just around the key."""
    a, b = plate(page, "rest").crop(crop), plate(page, state).crop(crop)
    m = Image.new("L", (a.width * 4, a.height * 4))
    q = [(v - o) * 4 for v, o in zip(key, (crop[0], crop[1], crop[0], crop[1]))]
    ImageDraw.Draw(m).rounded_rectangle((q[0] - 9, q[1] - 10, q[2] + 9, q[3] + 16), 40, fill=255)
    m = m.filter(ImageFilter.GaussianBlur(3)).resize(a.size, Image.LANCZOS)
    return Image.composite(b, a, m)


def key_crop(q):
    return (int(q[0] - 5), int(q[1] - 5), int(q[2] + 5), int(q[3] + 7))


def switch(pid, name, q, area, k=1, n=1):
    """A key that stays lit: a two-picture button over the key, and a transparent one over the key and its print."""
    c = key_crop(q)
    on, off = asset("key_%s_on.png" % name, lambda: lit_key(PAGE, c, q)), asset("key_%s_off.png" % name, lambda: plate(PAGE, "rest").crop(c))
    kids.append(entry(name, "Button", button_data(on, off, k, n), rect(c[0], c[1], c[2] - c[0], c[3] - c[1]), "No", "Show", "Always", remap=[("Data", handle(pid))]))
    hit(pid, area, k, n)
    if (index_of(pid) == k) if n > 1 else value_of(pid) > 0.5:
        fg.alpha_composite(assets[on], c[:2])


def led_strip(spots, frames, pad=9):
    """A film strip over a group of lamps; frames lists, per frame, which of them are lit."""
    x0, y0 = min(x for x, _ in spots) - pad, min(y for _, y in spots) - pad
    x1, y1 = max(x for x, _ in spots) + pad, max(y for _, y in spots) + pad
    x0, y0, x1, y1 = (int(round(v)) for v in (x0, y0, x1, y1))
    a, b = plate(PAGE, "rest").crop((x0, y0, x1, y1)), plate(PAGE, "lit").crop((x0, y0, x1, y1))
    out = []
    for on in frames:
        m = Image.new("L", (a.width * 4, a.height * 4))
        halo = Image.new("L", m.size)
        for i in on:
            cx, cy = (spots[i][0] - x0) * 4, (spots[i][1] - y0 - 0.8) * 4
            ImageDraw.Draw(m).ellipse((cx - 25, cy - 25, cx + 25, cy + 25), fill=255)
            ImageDraw.Draw(halo).ellipse((cx - 26, cy - 26, cx + 26, cy + 26), fill=130)
        im = a.copy()
        if on:
            halo = halo.filter(ImageFilter.GaussianBlur(8)).resize(a.size, Image.LANCZOS)
            green = len(spots) == 8
            for i in on:
                col = G.GREEN if green and i < 4 else G.LED_RED
                part = halo
                if green:
                    half = Image.new("L", a.size)
                    ImageDraw.Draw(half).rectangle((0, 0, a.width, a.height // 2 - 1) if i < 4 else (0, a.height // 2, a.width, a.height), fill=255)
                    part = ImageChops.multiply(halo, half)
                im.paste(Image.new("RGBA", a.size, col + (255,)), (0, 0), part)
            im = Image.composite(b, im, m.filter(ImageFilter.GaussianBlur(2)).resize(a.size, Image.LANCZOS))
        out.append(im)
    return art.strip(out), x0, y0


def leds(pid, name, spots, frames):
    im, x, y = led_strip(spots, frames)
    lamp(pid, asset("led_%s.png" % name, lambda: im), len(frames), x, y)


# ---- controls ----------------------------------------------------------------------------------------------------------------------
def knob_cell(pid, x, y, kind, q, text=None, size=26, qlink=True):
    """A knob in its cell q. text = where its value stands, or None (the small black window says it)."""
    b = BOX[kind]
    file = asset("wedge_mini.png" if kind == "mini" else "wedge.png", lambda: art.wedge_strip(b, G.MINI if kind == "mini" else 1.0, FRAMES))
    x0, y0, x1, y1 = q
    w, h = x1 - x0, y1 - y0
    over = "bipolar overlay" if Q[ID[pid]]["lo"] < 0 and Q[ID[pid]]["lo"] == -Q[ID[pid]]["hi"] else "knob overlay"
    key = "knob %d %d %d %d %s %s %s" % (w, h, x - x0, y - y0, "" if text is None else rect(*text), over, qlink)
    if key not in defs:
        parts = [focus(w, h), entry("knob", "Knob", knob_filmstrip_data(file, FRAMES), rect(x - x0 - b / 2, y - y0 - b / 2, b, b), "No", "Show", "Always")]
        if text:
            parts.append(entry("value", "Label", label(size, INK, "left"), rect(text[0] - x0, text[1] - y0, text[2] - text[0], text[3] - text[1]), "No", "Show", "Always"))
        defs[key] = comp(acts(over, qlink), parts, "00000000")
    kids.append(entry(Q[ID[pid]]["name"], key, obj(("version", 1), ("handleName", "Data")), rect(x0, y0, w, h), "Yes", "Hide", "Always", remap=[("Data", handle(pid))]))
    touched(pid, q)
    fg.alpha_composite(frame_of(file, FRAMES, int(round(value_of(pid) * (FRAMES - 1)))), (int(x - b / 2), int(y - b / 2)))
    if text:
        say(text, SHOW.get(pid + "_text", P[ID[pid]]["display"]), size, INK, "lm", pid)


def say(q, s, size, col, anchor, pid):
    f = art.font(int(round(size * 0.72)))
    texts = [s] + (Q[ID[pid]]["choices"] or [])
    for t in texts:
        if f.getlength(t) > q[2] - q[0] - 2:
            wide.append((PAGE, pid, t))
    ImageDraw.Draw(fg).text((q[0] if anchor == "lm" else (q[0] + q[2]) / 2.0, (q[1] + q[3]) / 2.0), s, font=f, fill=col, anchor=anchor)


def around(pids, gap=2):
    """The Q-Link frame: the same small gap round everything it holds."""
    names = {Q[ID[p]]["name"] for p in pids}
    q = [t[2:] for t in touch if t[0] == len(tabs) and t[1] in names]
    a, b, c, d = min(t[0] for t in q) - gap, min(t[1] for t in q) - gap, max(t[2] for t in q) + gap, max(t[3] for t in q) + gap
    return rect(a, b, c - a, d - b)


def window(pid, name, q, size):
    """A small dark glass with a parameter's text in it."""
    kids.append(entry(name, "Label", label(size, RED), rect(q[0] + 2, q[1], q[2] - q[0] - 4, q[3] - q[1]), "No", "Show", "Always", remap=[("Data", handle(pid))]))
    placed.add(pid)
    f = art.font(int(round(size * 0.72)))
    for t in (panel.ALL if pid == "part" else panel.FXTYPES if pid == "fxn" else []):
        if f.getlength(t) > q[2] - q[0] - 8:
            wide.append((PAGE, pid, t))
    ImageDraw.Draw(fg).text(((q[0] + q[2]) / 2.0, (q[1] + q[3]) / 2.0), SHOW.get(pid + "_text", ""), font=f, fill=RED, anchor="mm")


def part_key(k, q):
    """A part key: a film strip (dark, lit, sounding, soft) on its lamp, and a transparent button over it and its name."""
    c = key_crop(q)

    def make():
        a, on, go = plate(PAGE, "rest").crop(c), lit_key(PAGE, c, q), lit_key(PAGE, c, q, "play")
        return art.strip([a, on, go, Image.blend(a, on, 0.42)])
    lamp("pl%d" % k, asset("part_%s%d.png" % ("" if PAGE == "PANEL" else "g", k), make), 4, c[0], c[1])
    hit("pk%d" % k, G.touches(PAGE)["pk%d" % k])


def dial():
    b = DIAL["box"]
    file = asset("dial.png", lambda: art.strip([Image.open(CHASSIS / "dial" / ("%02d.png" % f)).convert("RGBA") for f in range(DIAL["frames"])]))
    q = (314, 58, 442, 172)
    w, h = q[2] - q[0], q[3] - q[1]
    defs["dial"] = comp(acts("knob overlay"), [focus(w, h), entry("dial", "Knob", knob_filmstrip_data(file, DIAL["frames"]),
                                                                  rect(b[0] - q[0], b[1] - q[1], b[2] - b[0], b[3] - b[1]), "No", "Show", "Always")], "00000000")
    kids.append(entry("Dial", "dial", obj(("version", 1), ("handleName", "Data")), rect(q[0], q[1], w, h), "Yes", "Hide", "Always", remap=[("Data", handle("dial"))]))
    touched("dial", q)
    fg.alpha_composite(frame_of(file, DIAL["frames"], int(round(value_of("dial") * (DIAL["frames"] - 1)))), tuple(b[:2]))


def fader(pid, k, lamp_col=WHITE):
    q = G.fader_cell(PAGE, k)
    q = (q[0] + 2, q[1], q[2] - 2, q[3])
    t, win = G.fader_track(PAGE, k), G.fader_window(PAGE, k)
    t = (t[0] - 2, t[1], t[2] + 4, t[3])                      # the thumb's picture is a little wider than the cap: easier to hold
    asset("cap.png", lambda: Image.open(CHASSIS / "cap.png").convert("RGBA").crop((-2, 0, G.CAP_W + 2, G.CAP_H)))
    x0, y0 = q[:2]
    w, h = q[2] - q[0], q[3] - q[1]
    key = "fader %d %d %d" % (w, h, t[0] - x0)
    if key not in defs:
        defs[key] = comp(acts("knob overlay"), [
            focus(w, h),
            entry("slider", "Slider", obj(("version", 4), ("sliderType", "TrackAndThumb"), ("direction", "Vertical"), ("thumbImage", "cap.png"), ("thumbTrackVisible", False),
                                          ("revealedImage", ""), ("revealType", "Normal"), ("handleName", "Data")),
                  rect(t[0] - x0, t[1] - y0, t[2], t[3]), "No", "Show", "Always"),
            entry("value", "Label", label(27, RED), rect(win[0] - x0, win[1] - y0, win[2] - win[0], win[3] - win[1]), "No", "Show", "Always")], "00000000")
    kids.append(entry(Q[ID[pid]]["name"], key, obj(("version", 1), ("handleName", "Data")), rect(x0, y0, w, h), "Yes", "Hide", "Always", remap=[("Data", handle(pid))]))
    touched(pid, q)
    fg.alpha_composite(assets["cap.png"], (t[0], int(round(t[1] + (1 - value_of(pid)) * (t[3] - G.CAP_H)))))
    say(win, SHOW.get(pid + "_text", P[ID[pid]]["display"]), 27, RED, "mm", pid)


def step_keys(lamps, taps):
    for k in range(16):
        q = G.step_rect(k)
        c = (int(round(G.step_x(k) - 3)), q[1] - 6, int(round(G.step_x(k + 1) - 3)), q[3] + 8)

        def make():
            a, on, go = plate("PANEL", "rest").crop(c), lit_key("PANEL", c, q), lit_key("PANEL", c, q, "play")
            return art.strip([a, on, go, Image.blend(a, on, 0.42)])
        lamp(lamps % (k + 1), asset("step_%d.png" % (k + 1), make), 4, c[0], c[1])
        hit(taps % (k + 1), G.step_touch(k))


def bar_lamps():
    frames = []
    for v in range(25):
        now, shown = v // 5, v % 5
        frames.append([now - 1] * (now > 0) + [3 + shown] * (shown > 0))
    leds("bars", "bars_grid" if PAGE.startswith("GRID") else "bars", [s for row in G.bars(PAGE) for s in row], frames)
    # the little window with words
    x0, y0, x1, y1 = G.info(PAGE)
    kids.append(entry("read-out", "Label", label(33, RED), rect(x0 + 8, y0, x1 - x0 - 16, y1 - y0), "No", "Show", "Always", remap=[("Data", handle("info"))]))
    f = art.font(24)
    ImageDraw.Draw(fg).text(((x0 + x1) / 2.0, (y0 + y1) / 2.0), SHOW.get("info_text", "A.01"), font=f, fill=RED, anchor="mm")


# ---- pages -------------------------------------------------------------------------------------------------------------------------
def panel_page():
    knobs = G.panel_knobs()
    knob_cell("volume", *knobs["volume"], (22, 58, 110, 152))
    dial()
    for c, col in enumerate(panel.PANEL_COLS[1:]):
        right = 45 if c != 1 else 49                    # the delay and motion lamps stand close by: the Q-Link frame stays clear of them
        for r, pid in enumerate(col):
            x, y, kind = knobs[pid]
            below = knobs[col[r + 1]][1] - 36 if r < 3 else 421
            knob_cell(pid, x, y, kind, (x - 51, y - 36, x + right, min(y + 50, below)))
    digits = asset("digits.png", art.digit_strip)
    for n, (x, y) in enumerate(G.DIGITS):
        lamp("d%d" % (n + 1), digits, panel.SEG_FRAMES, x, y, int(SHOW.get("d%d" % (n + 1), 0)))
    L = G.PANEL_LEDS
    leds("peak", "peak", L["peak"], [[], [0]])
    leds("beat", "beat", L["beat"], [[], [0]])
    leds("row", "row", L["row"], [[i] for i in range(5)])
    leds("orig", "orig", L["orig"], [[], [0]])
    leds("ml", "motion", L["motion"], [[], [0], [1]])
    placed.update(("row", "ml"))
    a, b, c_, d_ = G.SAMPLE_NAME
    window("wl", "sample name", (a, b, c_, b + 21), 28)
    window("wl2", "sample name 2", (a, b + 21, c_, d_), 28)
    window("fxn", "effect name", G.FX_NAME, 28)
    keys, spots = {k: v[0] for k, v in G.keys(PAGE).items()}, G.touches(PAGE)
    for k in ("patset", "rec", "play", "roll", "dsync", "dmot", "fxmot"):
        switch(k, k, keys[k], spots[k])
    for m in range(4):
        switch("mode", "m%d" % m, keys["m%d" % m], spots["m%d" % m], m, 4)
    c = key_crop(keys["write"])
    lamp("wlamp", asset("write.png", lambda: art.strip([plate(PAGE, "rest").crop(c), lit_key(PAGE, c, keys["write"])])), 2, c[0], c[1])
    for k in ("up", "down", "write", "stop", "tap", "kw", "kfx", "km"):
        hit(k, spots[k])
    for k in range(1, 17):
        part_key(k, keys["pk%d" % k])
    bottom(True)
    return [rect(a, b, c - a, d - b) for a, b, c, d in G.PANEL_FRAMES] + [around(col) for col in panel.PANEL_COLS[1:]]


def bottom(steps):
    keys, spots = G.keys(PAGE), G.touches(PAGE)
    bar_lamps()
    step_keys("l%d", "st%d") if steps else step_keys("sl%d", "sk%d")
    for k in ("left", "right"):
        hit(k, spots[k])
    if steps:
        for k in ("keyb", "shift"):
            switch(k, k, keys[k][0], spots[k])


def steps_page():
    keys, spots = G.keys(PAGE), G.touches(PAGE)
    for i in range(len(panel.LANES)):
        switch("lane", "lane%d" % i, keys["lane%d" % i][0], spots["lane%d" % i], i, len(panel.LANES))
    x, y = G.LAST_KNOB
    q = G.LAST_STEP
    knob_cell("e_len", x, y, "mini", q, (548, 78, q[2] - 4, 106), 30, qlink=False)
    leds("ml", "steps_motion", G.STEPS_LEDS["motion"], [[], [0], [1]])
    switch("e_mute", "tab_mute", keys["mute"][0], spots["mute"])
    for k in ("km", "prev", "next"):
        hit(k, spots[k])
    window("part", "part name", G.PART_NAME, 33)
    for k in range(16):
        fader("f%d" % (k + 1), k)
    bottom(True)
    return [around(g, 1) for g in panel.QROWS[PAGE]]


def grid_page():
    keys, spots = G.keys(PAGE), G.touches(PAGE)
    tag, rows = G.slug(PAGE), G.grid_rows(PAGE)
    c = G.cell_touch(PAGE, 0, 5)                         # one cell's pictures serve them all: they lie on the same dark bed
    q = G.cell_rect(PAGE, 0, 5)
    c = (c[0], c[1], c[2], q[3] + 5)
    off, on = asset("cell_%s_off.png" % tag, lambda: plate(PAGE, "rest").crop(c)), asset("cell_%s_on.png" % tag, lambda: lit_key(PAGE, c, q))
    # what the page shows behind them is a row of dark cells, so a slow redraw never shows holes
    x0, _, x1, _ = G.head_rect(PAGE, 0)
    head = asset("head.png", lambda: art.head_strip(x1 - x0, G.HEAD_H, [G.cell_x(k) - x0 for k in range(16)], G.CELL_W))
    for r, p in enumerate(rows):
        for k in range(16):
            pid, t = "g%d_%d" % (p + 1, k + 1), G.cell_touch(PAGE, r, k)
            at = (t[0], t[1], t[2] - t[0], c[3] - c[1])
            kids.append(entry(Q[ID[pid]]["name"], "Button", button_data(on, off, 1, 1), rect(*at), "No", "Show", "Always", remap=[("Data", handle(pid))]))
            touched(pid, (t[0], t[1], t[2], t[1] + at[3]))
            if value_of(pid) > 0.5:
                fg.alpha_composite(assets[on], at[:2])
        lamp("at%d" % (p + 1), head, 17, x0, G.head_rect(PAGE, r)[1])
        part_key(p + 1, keys["pk%d" % (p + 1)][0])
    bar_lamps()
    for k in ("rec", "play", "mutek", "solo", "roll", "follow"):
        switch(k, "grid_" + k, keys[k][0], spots[k])
    for k in ("stop", "left", "right"):
        hit(k, spots[k])
    for c_, col in enumerate(panel.GRID_COLS):
        for r, pid in enumerate(col):
            x, y = G.grid_knob(c_, r)
            q = G.grid_cell(c_, r)
            knob_cell(pid, x, y, "knob", q, (x + 40, y - 3, q[2] - 1, y + 29), 26)
    return [around(col) for col in panel.GRID_COLS]


def song_page():
    keys, spots = G.keys(PAGE), G.touches(PAGE)
    for i in range(3):
        switch("slane", "slane%d" % i, keys["lane%d" % i][0], spots["lane%d" % i], i, 3)
    for k in ("song", "play"):
        switch(k, "song_" + k, keys[k][0], spots[k])
    hit("stop", spots["stop"])
    for k in range(16):
        fader("sf%d" % (k + 1), k)
    bottom(False)
    return [around(g, 1) for g in panel.QROWS[PAGE]]


def mix_page():
    boxes = []
    for c, col in enumerate(panel.MIX_COLS):
        for r, pid in enumerate(col):
            x, y = G.mix_knob(c, r)
            q = G.mix_cell(c, r)
            knob_cell(pid, x, y, "knob", q, (x + 44, y - 8, q[2] - 2, y + 28), 30)
            if G.mix_side(c, r) == "strip":
                px, py = G.mix_pan(c, r)
                knob_cell(pid.replace("level", "pan"), px, py, "mini", G.mix_pan_cell(c, r), qlink=False)
        boxes.append(around(col))
    keys, spots = G.keys(PAGE), G.touches(PAGE)
    for k in keys:
        switch(k, "mix_" + k, keys[k][0], spots[k])
    return boxes


def pads_plate():
    """The PADS page's still picture, painted like the print of the baked pages: the MIX page's case round brushed aluminium."""
    p = panel_paint.Page("PADS", "rest")
    p.frame((18, 52, G.W - 18, G.H - 18), 2)
    panel_paint.header(p, "PADS")
    p.text(G.W / 2.0, 82, "Tap a sound, then hit the pad you want for it.  The two pads swap.", 24)
    p.text(G.W / 2.0, 112, "Works with MIDI Notes: Pads", 24)
    for n, (box, glass) in enumerate(G.pad_tiles()):
        x0, y0, x1, y1 = box
        p.rect((x0 - 2, y0 - 2, x1 + 2, y1 + 4), panel_paint.INK, 12)
        p.rect(box, G.RUBBER, 10)
        if n < 10:
            p.text((x0 + x1) / 2.0, y0 + 48, panel.PAD_SOUNDS[n], 30)
            p.rect(glass, (10, 10, 11), 6)
        else:
            p.text((x0 + x1) / 2.0, (y0 + y1) / 2.0, "Reset All", 32)
    out = plate("MIX", "rest").copy()
    inner = (16, 12, G.W - 16, G.H - 14)
    out.paste(p.im.resize((G.W, G.H), Image.LANCZOS).convert("RGBA").crop(inner), inner[:2])
    return out


def lit_tile():
    """The tile that waits for its pad: a red frame and a pink wash."""
    (x0, y0, x1, y1), _ = G.pad_tiles()[0]
    im = Image.new("RGBA", (x1 - x0, y1 - y0))
    ImageDraw.Draw(im).rounded_rectangle((1, 1, x1 - x0 - 2, y1 - y0 - 2), 10, fill=G.PINK + (90,), outline=G.LED_RED + (255,), width=7)
    return im


def pads_page():
    count = len(Q[ID["learn"]]["choices"])
    asset("tile_on.png", lit_tile)
    for n, (box, glass) in enumerate(G.pad_tiles()):
        x0, y0, x1, y1 = box
        name = panel.PAD_SOUNDS[n] if n < 10 else "Reset All"
        remap = [("Data", handle("learn"))]
        kids.append(entry("lit " + name, "Button", button_data("tile_on.png", HIT_IMAGE, n + 1, count), rect(x0, y0, x1 - x0, y1 - y0),
                          "No", "Show", "Always", remap=remap))
        if n < 10:
            gx0, gy0, gx1, gy1 = glass
            pid = "pad%d" % n
            kids.append(entry(name, "Label", label(52, RED), rect(gx0, gy0, gx1 - gx0, gy1 - gy0), "No", "Show", "Always", remap=[("Data", handle(pid))]))
            placed.add(pid)
            ImageDraw.Draw(fg).text(((gx0 + gx1) / 2.0, (gy0 + gy1) / 2.0), "A%02d" % (n + 1), font=art.font(38), fill=RED, anchor="mm")
        kids.append(hit_button("tap " + name, n + 1, count, rect(x0, y0, x1 - x0, y1 - y0), remap=remap))
        touch.append((len(tabs), name, x0, y0, x1, y1))
    placed.add("learn")
    return []


# ---- the SAMPLE page: the slots and the file browser, painted like the print of the baked pages ------------------------------------
LINE_Y, LINE_H = 102, 50
BROWSE = [("bup", "Up", (30, 510, 144, 566)), ("bdown", "Down", (152, 510, 266, 566)), ("bback", "Back", (274, 510, 388, 566)), ("bload", "Load", (396, 510, 520, 566))]
SKEYS = [("slotm", "Slot -", (540, 188, 650, 244)), ("slotp", "Slot +", (658, 188, 768, 244)), ("sprev", "Preview", (776, 188, 888, 244)),
         ("sclear", "Clear", (540, 252, 650, 308)), ("snorm", "Normalize", (658, 252, 768, 308)), ("resamp", "Resample", (776, 252, 888, 308))]
PPREV, PNEXT, PNAME = (540, 352, 604, 408), (824, 352, 888, 408), (612, 358, 816, 402)
SWINDOWS = {"bpath": (30, 60, 520, 96), "bstat": (30, 572, 520, 604), "sname": (540, 60, 888, 100), "sinfo": (540, 106, 888, 140), "smem": (540, 146, 888, 180),
            "info": (540, 556, 888, 604)}
RLAMP = (874, 320)


def line_rect(k):
    return (30, LINE_Y + LINE_H * k, 520, LINE_Y + LINE_H * k + LINE_H - 2)


def sample_cell(c, r):
    x = 912 + 172 * c
    y = 58 + 137 * r
    return (x, y, x + 168, y + 132)


def sample_plate():
    p = panel_paint.Page("SAMPLE", "rest")
    p.frame((18, 52, G.W - 18, G.H - 18), 2)
    panel_paint.header(p, "SAMPLE")
    for q in list(SWINDOWS.values()) + [PNAME]:
        p.rect(q, (10, 10, 11), 5)
    p.rect((26, LINE_Y - 4, 524, LINE_Y + LINE_H * 7 + 2), (26, 27, 29), 6)
    for k in range(7):
        p.rect(line_rect(k), (44, 46, 50) if k == 3 else (12, 12, 13), 4)
        if k == 3:
            p.frame(line_rect(k), 2, G.PINK)
    for _, name, q in BROWSE + SKEYS + [("prev", "<", PPREV), ("next", ">", PNEXT)]:
        p.rect((q[0] - 2, q[1] - 2, q[2] + 2, q[3] + 3), panel_paint.INK, 9)
        p.rect(q, G.RUBBER, 7)
        p.text((q[0] + q[2]) / 2.0, (q[1] + q[3]) / 2.0, name, 24)
    p.text(714, 334, "Part", 19)
    p.text(714, 430, "Slot - and + give this part another slot.", 17)
    p.text(714, 452, "Tap a line to pick it, tap it again to open.", 17)
    p.text(714, 474, "Resample records this plugin's own output.", 17)
    p.text(714, 496, "There is no audio input.", 17)
    p.dot(RLAMP[0], RLAMP[1], 7)
    for c, names in enumerate((["Start", "End", "Pitch", "Filter"], ["Pieces", "Sensitivity", "Edit 1", "Edit 2"])):
        for r, t in enumerate(names):
            x0, y0, x1, y1 = sample_cell(c, r)
            x, y = (x0 + x1) // 2, y0 + 48
            p.dots(x, y, zero=(c, r) == (0, 2))
            panel_paint.fit(p, x, y0 + 93, t, 19, 160)
    out = plate("MIX", "rest").copy()
    inner = (16, 12, G.W - 16, G.H - 14)
    out.paste(p.im.resize((G.W, G.H), Image.LANCZOS).convert("RGBA").crop(inner), inner[:2])
    return out


def black_knobs():
    """The knob of the baked MIX page, so that this page's knobs are the same ones."""
    x, y = G.mix_knob(0, 0)
    a = plate("MIX", "rest").crop((x - 30, y - 34, x + 30, y + 30))
    m = Image.new("L", (240, 256))
    ImageDraw.Draw(m).ellipse((14, 14, 226, 240), fill=255)
    return a, m.resize(a.size, Image.LANCZOS)


def sample_page():
    bg = PAGE_BG
    knob, mask = black_knobs()
    for c, col in enumerate(panel.SAMPLE_COLS):
        for r, pid in enumerate(col):
            q = sample_cell(c, r)
            x, y = (q[0] + q[2]) // 2, q[1] + 48
            bg.paste(knob, (x - 30, y - 34), mask)
            knob_cell(pid, x, y, "knob", q, qlink=True)
            kids.append(entry("v " + Q[ID[pid]]["name"], "Label", label(30, INK), rect(q[0] + 2, q[1] + 103, q[2] - q[0] - 4, 28), "No", "Show", "Always", remap=[("Data", handle(pid))]))
            say((q[0] + 2, q[1] + 103, q[2] - 2, q[1] + 131), SHOW.get(pid + "_text", P[ID[pid]]["display"]), 30, INK, "mm", pid)
    d = ImageDraw.Draw(fg)
    for k in range(7):
        q = line_rect(k)
        kids.append(entry("line %d" % (k + 1), "Label", label(31, WHITE, "left"), rect(q[0] + 10, q[1], q[2] - q[0] - 16, q[3] - q[1]), "No", "Show", "Always",
                          remap=[("Data", handle("bl%d" % (k + 1)))]))
        placed.add("bl%d" % (k + 1))
        d.text((q[0] + 10, (q[1] + q[3]) / 2.0), SHOW.get("bl%d_text" % (k + 1), ""), font=art.font(22), fill=WHITE, anchor="lm")
        hit("bk%d" % (k + 1), q)
    for pid, q in list(SWINDOWS.items()):
        kids.append(entry(pid, "Label", label(29, RED), rect(q[0] + 6, q[1], q[2] - q[0] - 12, q[3] - q[1]), "No", "Show", "Always", remap=[("Data", handle(pid))]))
        placed.add(pid)
        d.text(((q[0] + q[2]) / 2.0, (q[1] + q[3]) / 2.0), SHOW.get(pid + "_text", ""), font=art.font(21), fill=RED, anchor="mm")
    window("part", "part name", PNAME, 33)
    for pid, _, q in BROWSE + SKEYS:
        hit(pid, q)
    hit("prev", PPREV)
    hit("next", PNEXT)
    on = Image.new("RGBA", (20, 20))
    ImageDraw.Draw(on).ellipse((3, 3, 16, 16), fill=G.LED_RED + (255,))
    off = Image.new("RGBA", (20, 20))
    ImageDraw.Draw(off).ellipse((3, 3, 16, 16), fill=(60, 14, 18, 255))
    lamp("rlamp", asset("rlamp.png", lambda: art.strip([off, on])), 2, RLAMP[0] - 10, RLAMP[1] - 10)
    return [around(col) for col in panel.SAMPLE_COLS]


def qmap(groups, rows):
    m = {(13 - 4 * g + k if rows else 13 + g - 4 * k): ID[pid] for g, ids in enumerate(groups) for k, pid in enumerate(ids)}
    return Obj(("Q-Link %d" % n, m.get(n, -1)) for n in range(1, 17))


wide = []
for num, (PAGE, fn, sub) in enumerate(panel.TABS):
    bg = PAGE_BG = pads_plate() if PAGE == "PADS" else sample_plate() if PAGE == "SAMPLE" else plate(PAGE, "rest").copy()
    fg = Image.new("RGBA", bg.size)
    kids = []
    boxes = {"PANEL": panel_page, "STEPS": steps_page, "GRID 1": grid_page, "GRID 2": grid_page, "SONG": song_page, "MIX": mix_page, "PADS": pads_page, "SAMPLE": sample_page}[PAGE]()
    assets["page_%d.png" % num] = bg.convert("RGB")
    rows = PAGE in panel.QROWS
    cols = panel.QLINKS.get(PAGE, [])
    if PAGE == "SAMPLE":   # Sample Bank beside Part (which slot it loads into) on the Q-Links: all a host without a touch screen has
        cols = [["sbank", "part"] + cols[0][:2], cols[1], cols[0][2:]]
    tabs.append(obj(("version", 1), ("tabName", PAGE), ("fnKeyIndex", fn), ("fnKeySubIndex", sub),
                    ("componentDefinition", comp([], kids, argb(G.ALU), bg_image="page_%d.png" % num)), ("qlinkBoundsData", boxes)))
    links.append(obj(("Tab", fn + 1), ("SubTab", sub + 1), ("Bank Direction", "RowTopDown" if rows else "Column"),
                     ("Q-Links", qmap(panel.QROWS[PAGE] if rows else cols, rows))))
    im = bg.copy()
    im.alpha_composite(fg)
    name = "%d-%s" % (num + 1, PAGE.replace(" ", "_"))
    im.convert("RGB").save(args.preview / (name + ".png"))
    d = ImageDraw.Draw(im)
    for b in boxes:
        x, y, w, h = map(int, b.split())
        d.rounded_rectangle((x, y, x + w, y + h), 5, outline=(255, 60, 70), width=2)
    im.convert("RGB").save(args.preview / (name + " (Q-Link frames).png"))

# ---- checks ------------------------------------------------------------------------------------------------------------------------
for a in range(len(touch)):
    for b in range(a + 1, len(touch)):
        (ta, na, *p), (tb, nb, *q) = touch[a], touch[b]
        if ta == tb and p[0] < q[2] and q[0] < p[2] and p[1] < q[3] and q[1] < p[3]:
            sys.exit("touch areas overlap on page %d: %s %s / %s %s" % (ta + 1, na, p, nb, q))
assert not wide, "texts too wide for their place: %s" % wide
OFF_PANEL = {"pattern", "tempo", "scale", "acclen", "metro", "start", "protect", "notes", "chan", "velo", "knobs", "base", "view", "bank", "octave", "songpos",
             "sview", "fxtype", "rtype", "sbank"}    # the dial, Select, Shift + a step key and the Effect key set these
OFF_PANEL |= {"%s_%s" % (q[0], k) for q in panel.PARTS for k in ("pitch", "filter", "start", "end", "rev", "fx", "smp", "roll", "mot", "len")}     # the knobs stand for these
missing = [q["id"] for q in Q if q["group"] != "live" and q["id"] not in placed and q["id"] not in OFF_PANEL]
assert not missing, "not on any page: %s" % missing

total = 0
for name, im in assets.items():
    im.save(args.out / name, optimize=True)
    if not name.startswith("page_"):
        total += im.width * im.height * 4
        if im.width * im.height * 4 > 4e5:
            print("  %-16s %4d x %-6d %5.2f MB" % (name, im.width, im.height, im.width * im.height * 4 / 1e6))
print("skin: %d pictures, film strips and keys unpack to %.1f MB (pages %.1f MB)" % (len(assets), total / 1e6, len(tabs) * G.W * G.H * 4 / 1e6))
art.tile_art(*(plate("PANEL", s) for s in ("rest", "lit", "play"))).save(args.params.parent / "tile_art.png")

strings = [obj(("key", handle(q["id"])), ("value", q["choices"])) for q in Q if q["choices"]]
info = obj(("version", 1), ("type", "CompleteDescription"))
tui = obj(("version", 1),
          ("componentDefinitions", obj(("version", 2), ("importFiles", []), ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs.items()]))),
          ("replacementStrings", strings), ("info", info), ("tabs", tabs))
q = obj(("version", 4), ("info", info), ("Screen Mode Q-Links", obj(("version", 4), ("map", links))), ("Program Mode Q-Links", qmap(panel.QLINKS["PANEL"], False)))
for file, data in (("TUI", obj(("pageData", tui))), ("Q-Links", q)):
    (args.out / (file + ".json")).write_text(dump_json(data) + "\n", encoding="utf-8")
