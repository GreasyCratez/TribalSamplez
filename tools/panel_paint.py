"""panel_paint.py - the print on Tribal Samplez's panel, one picture per page (3 x screen pixels), in three states of its keys.

    python tools/panel_paint.py          writes tools/chassis/print_<page>_<panel|rest|lit|play>.png (panel = without the keys)

Brushed aluminium, the teal corner, black title bars with white serif capitals, dots round the knobs, wave pictures, the names.
The faces of the keys are painted here too, because render_plates.py projects this picture on them: white rubber at rest, pink when lit,
red when the sequencer is on them. All lettering and drawing is ours; the only mark is the Greasy.wtf mark (gc_mark.stamp).
"""
import math
import sys
from functools import lru_cache
from itertools import groupby
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import gc_mark  # noqa: E402
import panel  # noqa: E402
import panel_geom as G  # noqa: E402

S = 3
OUT = HERE / "chassis"
INK = (4, 4, 5)
STATES = ("rest", "lit", "play")


@lru_cache(None)
def font(size, bold=True, digits=False):
    if digits:                      # the letters' own digits are old-fashioned; these stand like print on a panel
        return ImageFont.truetype(str(HERE / "fonts" / ("LinLibertine_%s_G.ttf" % ("RB" if bold else "R"))), int(round(size * S * 0.99)))
    return ImageFont.truetype(str(HERE / "fonts" / ("DavidLibre-%s.ttf" % ("Bold" if bold else "Regular"))), int(round(size * S)))


class Page:
    def __init__(self, name, state):
        self.name, self.state = name, state
        self.im = aluminium().copy()
        self.d = ImageDraw.Draw(self.im)

    # ---- drawing in screen pixels -------------------------------------------------------------------------------------
    def rect(self, q, fill, r=0):
        x0, y0, x1, y1 = (v * S for v in q)
        if r:
            self.d.rounded_rectangle((x0, y0, x1 - 1, y1 - 1), r * S, fill=fill)
        else:
            self.d.rectangle((x0, y0, x1 - 1, y1 - 1), fill=fill)

    def frame(self, q, w=1.6, col=INK):
        x0, y0, x1, y1 = q
        for a in ((x0, y0, x1, y0 + w), (x0, y1 - w, x1, y1), (x0, y0, x0 + w, y1), (x1 - w, y0, x1, y1)):
            self.rect(a, col)

    def line(self, pts, w=1.5, col=INK):
        self.d.line([(x * S, y * S) for x, y in pts], fill=col, width=max(1, int(round(w * S))), joint="curve")

    def dot(self, x, y, r, col=INK):
        self.d.ellipse(((x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S), fill=col)

    def text(self, x, y, s, size=17, col=INK, bold=True, at="m", track=0.0, squeeze=1.0, slant=0.0):
        """Text whose capitals are centred on y; at = l, m or r. squeeze narrows it, slant leans it."""
        f, num = font(size, bold), font(size, bold, True)
        runs = [(c, num if c.isdigit() else f) for c in s] if track else [("".join(g), num if k else f) for k, g in groupby(s, str.isdigit)]
        wide = sum(q.getlength(c) for c, q in runs) + (track * S * (len(s) - 1) if track else 0)
        up = f.getbbox("H", anchor="ls")
        h = -up[1]
        im = Image.new("L", (int(wide) + 40, int(h * 2.2)), 0)
        d = ImageDraw.Draw(im)
        base = int(h * 1.5)
        cx = 20.0
        for c, q in runs:
            d.text((cx, base), c, font=q, fill=255, anchor="ls")
            cx += q.getlength(c) + track * S
        if slant:
            im = im.transform((im.width + int(slant * im.height), im.height), Image.AFFINE, (1, slant, -slant * base, 0, 1, 0), Image.BICUBIC)
        if squeeze != 1.0:
            im = im.resize((max(1, int(im.width * squeeze)), im.height), Image.LANCZOS)
        w = wide * squeeze
        x0 = x * S - (0 if at == "l" else w / 2.0 if at == "m" else w) - 20 * squeeze
        self.im.paste(Image.new("RGB", im.size, tuple(col)), (int(round(x0)), int(round(y * S + h / 2.0 - base))), im)
        return w / S

    # ---- parts of the panel ---------------------------------------------------------------------------------------------
    def bar(self, x0, y0, x1, h, title, size=17):
        self.rect((x0, y0, x1, y0 + h), INK)
        if title:
            self.text((x0 + x1) / 2.0, y0 + h / 2.0, title, size, G.WHITE, track=0.6)

    def groove(self, x0, y, x1):
        self.rect((x0, y - 1.6, x1, y + 1.6), INK)
        self.rect((x0, y + 1.6, x1, y + 2.6), (236, 236, 238))

    def dots(self, x, y, r=G.RING, col=INK, zero=False, size=1.9):
        for i in range(11):
            a = math.radians(-G.SWEEP / 2.0 + G.SWEEP * i / 10.0)
            if zero and i == 5:
                continue
            self.dot(x + r * math.sin(a), y - r * math.cos(a), size, col)

    def wave(self, x, y, kind, w=24, h=12):
        """0 saw down, 1 square, 2 triangle, 3 sample and hold, 4 noise, 5 envelope, 6 sine"""
        a, b = y + h / 2.0, y - h / 2.0
        if kind == 0:
            pts = [(x, a), (x, b), (x + w / 2, a), (x + w / 2, b), (x + w, a)]
        elif kind == 1:
            q = w / 4.0
            pts = [(x, a), (x, b), (x + q, b), (x + q, a), (x + 2 * q, a), (x + 2 * q, b), (x + 3 * q, b), (x + 3 * q, a), (x + w, a)]
        elif kind == 2:
            pts = [(x, y), (x + w / 8, b), (x + 3 * w / 8, a), (x + 5 * w / 8, b), (x + 7 * w / 8, a), (x + w, y)]
        elif kind == 3:
            pts, q = [], w / 5.0
            for i, v in enumerate((0.35, 0.9, 0.1, 0.65, 0.3)):
                pts += [(x + i * q, a - v * h), (x + (i + 1) * q, a - v * h)]
        elif kind == 4:
            pts = [(x + w * i / 12.0, a - v * h) for i, v in enumerate((0.5, 0.95, 0.2, 0.75, 0.05, 0.6, 0.35, 1.0, 0.1, 0.7, 0.25, 0.85, 0.5))]
        elif kind == 5:
            pts = [(x, a), (x + 2, b)] + [(x + 2 + (w - 2) * i / 10.0, a - h * math.exp(-i / 2.6)) for i in range(1, 11)]
        else:
            pts = [(x + w * i / 24.0, y - h / 2.0 * math.sin(2 * math.pi * i / 24.0)) for i in range(25)]
        self.line(pts, 1.9 if kind != 4 else 1.4)

    def arrow(self, x0, y0, x1, y1, w=1.2, h=4.0):
        self.line([(x0, y0), (x1, y1)], w)
        dx, dy = x1 - x0, y1 - y0
        n = math.hypot(dx, dy)
        dx, dy = dx / n, dy / n
        self.d.polygon([(px * S, py * S) for px, py in ((x1, y1), (x1 - h * dx - h * 0.5 * dy, y1 - h * dy + h * 0.5 * dx), (x1 - h * dx + h * 0.5 * dy, y1 - h * dy - h * 0.5 * dx))], fill=INK)


@lru_cache(None)
def aluminium():
    """Brushed along the panel: long fine streaks, no two rows alike."""
    rng = np.random.default_rng(16)
    w, h = G.W * S, G.H * S
    img = np.zeros((h, w), np.float32)
    for grainlen, amount in ((60, 3.4), (320, 4.2), (1500, 3.2)):
        n = max(4, w // grainlen + 3)
        coarse = rng.normal(0, 1, (h, n)).astype(np.float32)
        img += amount * np.asarray(Image.fromarray(coarse).resize((w, h), Image.BICUBIC))
    img = np.clip(img, -16, 16)
    base = np.array(G.ALU, np.float32)
    sheen = 6 * np.sin(np.linspace(0.3, 2.6, w, dtype=np.float32))[None, :]
    return Image.fromarray(np.clip(base[None, None, :] + (img + sheen)[:, :, None], 0, 255).astype(np.uint8), "RGB")


def shade(im, q, col, r, deep=0.0):
    """A key's face: lighter in the middle when it is lit from below, plain rubber otherwise."""
    x0, y0, x1, y1 = (int(v * S) for v in q)
    w, h = x1 - x0, y1 - y0
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    d = np.minimum(1, np.hypot((xx - w / 2) / (0.62 * w), (yy - h * 0.55) / (0.62 * h)))
    c = np.array(col, np.float32)
    hot = np.minimum(255, c * 0.55 + 255 * 0.45) if deep else c
    a = (hot[None, None, :] * (1 - d[:, :, None]) + c[None, None, :] * d[:, :, None]) * (1 - deep * 0.16 * (d[:, :, None] ** 3))
    face = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), "RGB")
    im.paste(face, (x0, y0))


def key_face(p, name, q, kind):
    x0, y0, x1, y1 = q
    cx, cy = (x0 + x1) / 2.0, (y0 + y1) / 2.0
    lit = p.state != "rest"
    if kind == "black":
        rim = G.WHITE if not lit else G.GREEN if name == "play" else G.LED_RED if name == "rec" else G.WHITE
        p.rect((x0 - 4, y0 - 4, x1 + 4, y1 + 4), rim)
        p.rect((x0 + 4.5, y0 + 4.5, x1 - 4.5, y1 - 4.5), (12, 12, 13), 3)
        if name == "rec":
            p.dot(cx, cy, 10, G.WHITE if not lit else G.LED_RED)
        elif name == "stop":
            p.rect((cx - 9, cy - 9, cx + 9, cy + 9), G.WHITE)
        else:
            p.d.polygon([(v * S, u * S) for v, u in ((cx - 17, cy - 10), (cx - 17, cy + 10), (cx + 1, cy))], fill=rim)
            for dx in (6, 13):
                p.rect((cx + dx, cy - 9, cx + dx + 4, cy + 9), rim)
        return
    col = G.RUBBER if not lit else G.RED if p.state == "play" else G.PINK
    shade(p.im, (x0 - 4, y0 - 4, x1 + 4, y1 + 4), col, 0, 1.0 if lit else 0.0)
    ink = INK
    if kind == "step":
        k = int(name[1:]) - 1
        if k in G.BLACKS:
            p.rect((cx - 17, y0 + 11, cx + 17, y0 + 57), (20, 19, 20), 3)
            p.rect((cx - 16, y0 + 12, cx + 16, y0 + 13.4), (74, 72, 74))
            ink = G.WHITE if not lit else (255, 214, 214)
        p.text(cx, y0 + 28, str(k + 1), 25, ink)
    elif name in ("left", "right", "up", "down"):
        t = 6.5
        tri = {"left": ((t, -t), (t, t), (-t, 0)), "right": ((-t, -t), (-t, t), (t, 0)), "up": ((-t, t * 0.8), (t, t * 0.8), (0, -t)), "down": ((-t, -t * 0.8), (t, -t * 0.8), (0, t))}[name]
        p.d.polygon([((cx + a) * S, (cy + b) * S) for a, b in tri], fill=INK)
    elif name == "tap":
        p.text(cx, cy, "TAP", 24, INK, track=0.5)
    elif name == "shift":
        p.text(cx, cy, "Shift", 20, INK)
    elif name in ("prev", "next"):
        t = 8 if name == "prev" else -8
        p.d.polygon([((cx + a) * S, (cy + b) * S) for a, b in ((t * 0.8, -8), (t * 0.8, 8), (-t, 0))], fill=INK)
    elif name in ("dsync", "dmot", "fxmot") and kind == "rubber":
        p.dot(cx, cy, 5, INK)
    elif name == "roll" and kind == "rubber":
        p.text(cx, cy, "ROLL", 22, INK, track=0.5)
    elif name.startswith("pk") and kind == "tab":
        words = panel.ALL[int(name[2:]) - 1].split()
        if words[-1].isdigit():
            words = [" ".join(words)]
        for i, t in enumerate(words):
            f = p.text(-900, 0, t, 19)
            p.text(cx, cy + (i - (len(words) - 1) / 2.0) * 18, t, 19, INK, squeeze=min(1.0, (x1 - x0 - 7) / f))
    elif kind == "tab":
        s = {"mute": "Mute", "km": "Motion", "song": "Play Song", "mutek": "Mute", "solo": "Solo", "roll": "Roll", "follow": "Follow", "dsync": "Sync",
             "dmot": "Dly Motion", "fxmot": "FX Motion"}.get(name)
        if name.endswith("_mute"):
            s = "Mute"
        if s is None:
            s = (panel.SLANES if p.name == "SONG" else panel.LANES)[int(name[4:])]
        f = p.text(-900, 0, s, 20)                       # measured off the page
        p.text(cx, cy, s, 20, INK, squeeze=min(1.0, (x1 - x0 - 10) / f))


def header(p, tag):
    """The boxed name with one letter turned black, the red line of words, our mark."""
    x0, y0, x1, y1 = 32, 16, 398, 44
    p.frame((x0, y0, x1, y1), 1.5)
    word = "TRIBAL SAMPLEZ"
    cell = (x1 - x0) / (len(word) - 0.5)
    x = x0
    for i, c in enumerate(word):
        w = cell * (0.5 if c == " " else 1.0)
        if i == 7:
            p.rect((x, y0, x + w, y1), INK)
        p.text(x + w / 2.0, (y0 + y1) / 2.0, c, 26, G.WHITE if i == 7 else INK)
        x += w
    p.text(406, 27.5, "S", 45, G.FIELD, at="l", slant=0.32)
    p.text(456, 37, "SAMPLE DRUM MACHINE", 17, G.FIELD, at="l", track=4.2, slant=0.18)
    p.text(1150, 33, tag, 23, INK, at="r")
    gc_mark.stamp(p.im, 1162 * S, int(13 * S), 92 * S, INK)


def bar_lamps(p):
    for i, x in enumerate(x for x, _ in G.bars(p.name)[0]):
        ys = [row[0][1] for row in G.bars(p.name)]
        p.line([(x, ys[0]), (x, ys[1])], 1.0)
        if i < 3:
            for y in ys:
                for q in range(3):
                    p.dot(x + 6 + 2.6 * q, y, 0.7)


def step_row(p, functions=True):
    """Select, the bar lamps, the read-out, the sixteen keys and what is printed round them."""
    p.text(56, 447, "Select", 17)
    p.line([(80, 447), (91, 447)], 1.2)
    bar_lamps(p)
    p.rect(G.INFO, (10, 10, 11), 5)
    p.rect((95, 467.5, 1256, 471), INK)
    if functions:
        p.text(1062, 449, "KEYBOARD", 19, track=0.6)
        groups = [(0, 3, "PATTERN LENGTH"), (4, 6, "PATTERN SCALE / BEAT"), (7, 7, ""), (8, 11, "PART FUNCTION"), (12, 15, "PATTERN FUNCTION")]
        for a, b, t in groups:
            p.bar(G.step_x(a), 569, G.step_x(b) + G.KEY_W, 14, t, 15)
        words = ["1", "2", "3", "4", "x16", "x16", "x12", "Swing", "Move Data", "Copy Part", "Clear Motion", "Clear Part", "Paste Part", "Random Part", "Undo", "Reload Pattern"]
        for k, w in enumerate(words):
            cx = G.step_x(k) + G.KEY_W / 2.0
            if 4 <= k < 7:
                note(p, cx - 17, 593, k - 4)
                p.text(cx + 8, 593, w, 17)
                continue
            for i, t in enumerate(w.split()):
                p.text(cx, 593 + 14 * i, t, 17 if len(w.split()) == 1 else 16)
        p.text(55, 465, "Keyboard", 14.5)


def note(p, x, y, kind):
    """A sixteenth, a thirty-second, and an eighth with a 3 for triplets."""
    p.d.ellipse(((x - 4) * S, (y + 2.5) * S, (x + 2.4) * S, (y + 7.4) * S), fill=INK)
    p.line([(x + 1.8, y + 5), (x + 1.8, y - 8)], 1.3)
    for i in range((2, 3, 1)[kind]):
        p.line([(x + 1.8, y - 8 + 3.6 * i), (x + 6.4, y - 4.4 + 3.6 * i)], 1.6)
    if kind == 2:
        p.text(x + 9, y - 5, "3", 11)


def fit(p, x, y, t, size, room, at="m", col=INK):
    """Print that is squeezed when its place is narrow."""
    w = p.text(-900, 0, t, size)
    p.text(x, y, t, size, col, at=at, squeeze=min(1.0, room / w))


def panel_page(p):
    x0, y0, x1, y1 = G.BODY
    p.frame((x0, y0, x1, y1), 2)
    # the teal corner
    p.rect(G.FIELD_BOX, G.FIELD)
    p.rect(G.STRIP_BOX, G.STRIP)
    W = G.WHITE
    p.text(30, 67, "MASTER VOLUME", 15.5, W, at="l", squeeze=0.76)
    p.dots(*G.VOLUME, col=W)
    p.rect(G.WINDOW, (6, 5, 6), 6)
    for i, t in enumerate(("PATTERN", "SET")):
        p.text(65, 206 + 14 * i, t, 16, W, squeeze=0.92)
    p.text(G.PEAK[0] - 11, G.PEAK[1], "Peak", 16, W, at="r")
    p.text(G.BEAT[0] + 11, G.BEAT[1], "Beat", 16, W, at="l")
    top = G.MATRIX_Y - G.MATRIX_PITCH / 2.0
    for i in range(6):
        y = top + G.MATRIX_PITCH * i
        p.line([(116, y), (398, y)], 1.0, W)
    words = [["Pattern", "Tempo", "Step Level", "Step Pitch", "Step Rec"], ["Song", "Position", "Pattern", "Repeats", "Tune Ofs"],
             ["Metronome", "Roll", "Start", "Protect", "Follow"], ["Notes", "Channel", "Velo", "Knobs", "1st Pad"]]
    for c, col in enumerate(words):
        for r, t in enumerate(col):
            w = p.text(-900, 0, t, 16.5, W, bold=False)
            p.text(G.MATRIX[c], G.MATRIX_Y + G.MATRIX_PITCH * r, t, 16.5, W, at="l", squeeze=min(0.93, (68, 62, 74, 40)[c] / w), bold=False)
    p.text(421, 263, "WRITE", 15.5, W, squeeze=0.95)
    for x, t in zip(G.MODE_X, ("PATTERN", "SONG", "GLOBAL", "MIDI")):
        p.text(x, 341, t, 15.5, W, squeeze=0.95)
    # the silver part
    for x in (G.AMP_X, G.DEL_X, G.SEL_X):
        p.rect((x - 2, 54, x + 2, 422), INK)
    p.rect((446, 52, 449, 424), INK)
    p.bar(454, 58, 662, 19, "PART", 18)
    p.bar(674, 58, 766, 19, "SHAPE", 18)
    p.bar(778, 58, 938, 19, "DELAY", 18)
    p.bar(950, 58, 1256, 19, "PART SELECT", 18)
    names = {"e_pitch": "Pitch", "e_filter": "Filter", "e_level": "Level", "e_pan": "Pan", "e_start": "Start", "e_end": "End", "e_rev": "Reverse",
             "e_fx": "Effect", "ddep": "Depth", "dtime": "Time", "edit1": "Edit 1", "edit2": "Edit 2"}
    for pid, (x, y, _) in G.panel_knobs().items():
        if pid == "volume":
            continue
        zero = pid in ("e_pitch", "e_pan")
        p.dots(x, y, zero=zero or pid in ("dtime", "edit2"))     # no top dot where the name above comes close
        if zero:
            p.text(x, y - G.RING, "0", 15)
        fit(p, x, y + 40, names[pid], 17.5, 94)
    # the sample, original value, the effect
    p.text(G.SUB_X + 27, 137, "Sample", 17.5)
    p.rect(G.SAMPLE_NAME, (6, 5, 6), 4)
    p.rect((558, 199, 666, 221), INK)
    p.text(579, 210, "Original Value", 16.5, W, at="l", squeeze=0.72)
    p.groove(560, 236, 664)
    p.text(G.SUB_X + 27, 256, "Effect", 17.5)
    p.rect(G.FX_NAME, (6, 5, 6), 4)
    p.text((558 + 666) / 2.0, 356, "picks the effect", 15.5)
    # delay, effect and motion
    p.text(G.DSUB_X + 27, 134, "Sync", 17.5)
    p.text(G.DSUB_X + 27, 206, "Motion", 17.5)
    p.bar(778, 239, 938, 18, "EFFECT", 17)
    p.text(G.DSUB_X + 27, 314, "Motion", 17.5)
    fit(p, G.DSUB_X + 27, 376, "Motion Seq", 15.5, 60)
    for (x, y), t in zip(G.PANEL_LEDS["motion"], ("Smooth", "Hold")):
        fit(p, x + 11, y, t, 16, 42, at="l")
    # sixteen part keys, their names under them
    for k, t in enumerate(panel.PART_KEYS):
        a, b, c, d = G.pk_rect(k)
        fit(p, (a + c) / 2.0, d + 14, t, 17.5, G.PK_PX - 4)
    p.text(330, 436, "Rest", 15.5)


def fader_page(p):
    song = p.name == "SONG"
    p.frame((18, 52, G.W - 18, 424), 2)
    if song:
        p.text(55, G.LANE_T1 + 22, "Show", 18)
    else:
        p.text(55, G.LANE_T1 + 22, "Step", 18)
        p.text(55, G.LANE_T2 + 14, "Motion", 18)
        p.text(55, G.LANE_T2 + 31, "of", 16)
        x, y = G.LAST_KNOB
        p.dots(x, y, 25, size=1.5)
        p.text(548, 69, "Last Step", 17, at="l")
        for (lx, ly), t in zip(G.STEPS_LEDS["motion"], ("Smooth", "Trig Hold")):
            p.text(lx + 12, ly, t, 17, at="l")
        p.rect(G.PART_NAME, (10, 10, 11), 5)
    for g in G.fader_frames(p.name):
        p.rect(g, (28, 29, 31), 6)
    for k in range(16):
        x, y, w, h = G.fader_track(p.name, k)
        cx = x + w / 2.0
        for i in range(9):
            yy = y + G.CAP_H / 2.0 + (h - G.CAP_H) * i / 8.0
            long = i % 4 == 0
            for s in (-1, 1):
                p.line([(cx + s * 9, yy), (cx + s * (22 if long else 16), yy)], 1.2, (170, 171, 174) if long else (112, 113, 117))
        p.rect((cx - 4, y + 6, cx + 4, y + h - 6), (4, 4, 5), 4)
        p.rect(G.fader_window(p.name, k), (6, 5, 6), 4)
    top = G.fader_top(p.name) + G.VALUE_H + 8 + G.CAP_H / 2.0
    bot = G.FADER_B - 6 - G.CAP_H / 2.0
    p.text(55, top, "Max", 16)
    p.text(55, bot, "Min", 16)
    p.line([(55, top + 14), (55, bot - 14)], 1.2)
    p.d.polygon([(v * S, u * S) for v, u in ((55, top + 9), (51, top + 18), (59, top + 18))], fill=INK)
    if song:
        p.text(1062, 449, "PLACES IN THE SONG", 19, track=0.6)
        p.bar(95, 569, 1252, 14, "", 15)
        p.text(674, 594, "Each place plays a pattern a number of times, up to End.  Tap a key to choose where PLAY begins.", 18.5)
        p.text(55, 517, "Place", 18)


def grid_page(p):
    p.frame((18, 52, G.W - 18, 431), 2)
    for q in G.grid_beds(p.name):
        p.rect(q, (26, 27, 29), 5)
    rows = G.grid_rows(p.name)
    for r in range(len(rows)):
        for k in range(16):
            a, b, c, d = G.cell_rect(p.name, r, k)
            y = G.head_rect(p.name, r)
            p.rect((a + 1, y[1] + 2, c - 1, y[3] - 2), (52, 53, 56), 1)
    p.rect(G.GRID_INFO, (10, 10, 11), 5)
    bar_lamps(p)
    p.text(414, 545, "Select bar", 16)
    p.rect((527, 437, 529.5, G.H - 18), INK)
    names = [["Pitch", "Filter"], ["Level", "Pan"], ["Start", "End"], ["Reverse", "Effect"]]
    for c in range(4):
        for r in range(2):
            x, y = G.grid_knob(c, r)
            zero = (c, r) in ((0, 0), (1, 1))
            p.dots(x, y, zero=zero)
            if zero:
                p.text(x, y - G.RING, "0", 15)
            fit(p, x + 42, y - 16, names[c][r], 19, 96, at="l")
        if c:
            p.rect((G.GK_X0 + G.GK_P * c - 3, 442, G.GK_X0 + G.GK_P * c - 1, G.H - 20), INK)


def mix_page(p):
    for c in range(4):
        q = G.mix_box(c)
        p.frame(q, 2)
        p.bar(q[0] + 5, q[1] + 5, q[2] - 5, 21, G.MIX_TITLES[c], 19)
        for r in range(4):
            x, y = G.mix_knob(c, r)
            p.dots(x, y, zero=(c, r) == (2, 3))
            if (c, r) == (2, 3):
                p.text(x, y - G.RING, "0", 15)
            fit(p, x + 46, y - 22, G.MIX_NAMES[c][r], 20, 98, at="l")
            if G.mix_side(c, r) == "strip":
                px, py = G.mix_pan(c, r)
                p.dots(px, py, 25, size=1.5, zero=True)
                p.text(px, py - 26, "0", 13)
                p.text(px + 33, py, "Pan", 17, at="l")
            if r < 3:
                yy = (G.MIX_Y[r] + G.MIX_Y[r + 1]) / 2.0 + 3
                p.groove(q[0] + 12, yy, q[2] - 12)


def paint(name, state):
    p = Page(name, state)
    if name == "PANEL":
        panel_page(p)
    elif name == "MIX":
        mix_page(p)
    elif name.startswith("GRID"):
        grid_page(p)
    else:
        fader_page(p)
    header(p, {"GRID 1": "PARTS 1 TO 6A", "GRID 2": "6B TO ACCENT"}.get(name, name))
    if name in ("PANEL", "STEPS", "SONG"):
        step_row(p, name != "SONG")
    if state != "panel":
        for k, (q, kind) in G.keys(name).items():
            key_face(p, k, q, kind)
    return p.im


if __name__ == "__main__":
    from concurrent.futures import ProcessPoolExecutor
    OUT.mkdir(exist_ok=True)
    only = sys.argv[1:] or G.PAGES
    jobs = [(n, s) for n in only for s in ("panel",) + STATES]
    with ProcessPoolExecutor(2) as pool:
        for (n, s), im in zip(jobs, pool.map(paint, *zip(*jobs))):
            im.save(OUT / ("print_%s_%s.png" % (G.slug(n), s)))
    print("print: %d pictures" % len(jobs))
