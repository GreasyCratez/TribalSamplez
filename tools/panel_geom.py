"""panel_geom.py - where everything sits on Tribal Samplez's pages, in final screen pixels (1280 x 628).

The print painter (panel_paint.py), the Blender bake (render_plates.py) and the skin (make_skin.py) all read this one file, so the art,
the hardware and the touch areas cannot drift apart. It needs only panel.py (the parameter contract).

The bake's camera is orthographic and tilted TILT degrees: a rectangle on the panel stays a rectangle on the screen, and the top face of
a key lands exactly on the rectangle written here.

The instrument: the drum twin of Tribalz. A small silver groove box, brushed aluminium in a charcoal case, a teal corner with a
red seven-segment display and a big dial, white rubber keys that glow pink, black fluted knobs with a white wedge. Our own drawing and print.
"""
import math

import panel

W, H = 1280, 628
PPU = 100.0
TILT = 15.0
CT, ST = math.cos(math.radians(TILT)), math.sin(math.radians(TILT))
PANEL_Z = 0.42
SWEEP = 300.0                       # a knob's travel in degrees: the first and last dots of its scale
KNOB_R, KNOB_H = 0.25, 0.17         # in units of PPU pixels
DIAL_H = 0.17
MINI = 0.74                         # the small knobs
RING = 33                           # the scale's radius in pixels
KEY_Z = 0.09

ALU = (200, 201, 203)
FIELD = (0, 112, 120)              # the teal corner
STRIP = (52, 53, 56)
CASE = (58, 59, 62)
BLACK = (18, 18, 19)
WHITE = (246, 246, 244)
RUBBER = (238, 238, 236)
PINK = (250, 146, 152)              # a lit key
RED = (246, 62, 70)                 # the playing key
GREEN = (52, 226, 104)
LED_RED = (255, 38, 52)

PLATE = (12, 8, W - 12, H - 9)      # the aluminium
BODY = (18, 52, W - 18, 424)        # what the black hairline goes round
FIELD_BOX = (20, 54, 446, 350)
STRIP_BOX = (20, 350, 446, 422)
OSC_X, AMP_X, DEL_X, SEL_X, END_X = 448, 668, 772, 944, W - 20          # the grooves between the sections
PAGES = [t[0] for t in panel.TABS if t[0] not in ("PADS", "SAMPLE")]     # the pages Blender bakes; make_skin.py paints the other two itself

# ---- the sixteen step keys, one straight row -----------------------------------------------------------------------------
KEY0, PITCH, KEY_W = 95, 72.75, 66
KEY_T, KEY_B = 474, 560
BLACKS = {1, 4, 6, 9, 11, 13}       # the black keys of an octave that starts at A


def step_x(k):
    return KEY0 + PITCH * k


def step_rect(k):
    x = int(round(step_x(k)))
    return (x, KEY_T, x + KEY_W, KEY_B)


def step_touch(k):                  # the whole pitch, and the print under the key
    return (int(round(step_x(k) - 3)), KEY_T - 4, int(round(step_x(k + 1) - 3)), KEY_B + 8)


# a key: name -> (rect of its top, kind). kinds: rubber, step, round, black (transport), tab (a flat key with its name on it), cell (the grid)
SELECT = {
    "left": ((95, 431, 149, 463), "rubber"), "right": ((232, 431, 286, 463), "rubber"),
    "keyb": ((28, 477, 82, 513), "round"), "shift": ((28, 525, 82, 561), "round"),
}
SELECT_TOUCH = {"left": (91, 422, 153, 470), "right": (228, 422, 290, 470), "keyb": (16, 470, 90, 518), "shift": (16, 518, 90, 568)}
STEPS = {"s%d" % (k + 1): (step_rect(k), "step") for k in range(16)}
STEP_TOUCH = {"s%d" % (k + 1): step_touch(k) for k in range(16)}

MATRIX = [140, 212, 278, 358]       # left edge of each column's words
MATRIX_Y, MATRIX_PITCH, ROW_LED = 184, 22.5, 125
MODE_X = [167, 236, 312, 380]

FIELD_KEYS = {
    "patset": ((38, 164, 92, 194), "rubber"), "up": ((38, 238, 92, 272), "rubber"), "down": ((38, 290, 92, 324), "rubber"),
    "write": ((404, 186, 438, 250), "rubber"),
    "m0": ((MODE_X[0] - 27, 302, MODE_X[0] + 27, 330), "rubber"), "m1": ((MODE_X[1] - 27, 302, MODE_X[1] + 27, 330), "rubber"),
    "m2": ((MODE_X[2] - 27, 302, MODE_X[2] + 27, 330), "rubber"), "m3": ((MODE_X[3] - 27, 302, MODE_X[3] + 27, 330), "rubber"),
    "rec": ((34, 364, 104, 410), "black"), "stop": ((118, 364, 188, 410), "black"), "play": ((202, 364, 282, 410), "black"),
    "tap": ((300, 364, 360, 410), "rubber"), "roll": ((374, 364, 434, 410), "rubber"),
}
FIELD_TOUCH = {
    "patset": (24, 154, 108, 230), "up": (24, 231, 108, 280), "down": (24, 281, 108, 332), "write": (393, 178, 442, 276),
    "m0": (133, 297, 201, 349), "m1": (202, 297, 272, 349), "m2": (273, 297, 346, 349), "m3": (347, 297, 416, 349),
    "rec": (26, 352, 111, 421), "stop": (112, 352, 195, 421), "play": (196, 352, 290, 421), "tap": (292, 352, 366, 421), "roll": (367, 352, 442, 421),
}
# the silver half: Wave, Delay Type, Motion Seq, and the block of sixteen part keys (key 1 bottom left, like the MPC's pads)
SUB_X, DSUB_X = 566, 880
PART_KEYS = {"kw": ((SUB_X, 92, SUB_X + 54, 124), "rubber"), "kfx": ((SUB_X, 270, SUB_X + 54, 304), "rubber"), "dsync": ((DSUB_X, 90, DSUB_X + 54, 120), "rubber"),
             "dmot": ((DSUB_X, 162, DSUB_X + 54, 192), "rubber"), "fxmot": ((DSUB_X, 270, DSUB_X + 54, 300), "rubber"), "km": ((DSUB_X, 338, DSUB_X + 54, 364), "rubber")}
PART_TOUCH = {"kw": (558, 82, 666, 196), "kfx": (558, 248, 666, 360), "dsync": (874, 82, 941, 148), "dmot": (874, 150, 941, 226),
              "fxmot": (874, 262, 941, 325), "km": (874, 328, 941, 420)}
SAMPLE_NAME = (558, 148, 666, 190)  # the small glass with the sample's name, two lines
FX_NAME = (556, 314, 669, 340)      # the effect's name
PK_X, PK_Y, PK_W, PK_H, PK_PX, PK_PY = 958, 84, 62, 48, 76, 84.5


def pk_rect(k):
    c, r = k % 4, 3 - k // 4
    x, y = PK_X + PK_PX * c, PK_Y + PK_PY * r
    return (int(round(x)), int(round(y)), int(round(x)) + PK_W, int(round(y)) + PK_H)


def pk_touch(k):
    x, y, _, _ = pk_rect(k)
    return (x - 7, y - 5, x - 7 + PK_PX, y + 79)


for _k in range(16):
    PART_KEYS["pk%d" % (_k + 1)] = (pk_rect(_k), "part")
    PART_TOUCH["pk%d" % (_k + 1)] = pk_touch(_k)

VOLUME = (65, 112)
DIAL, DIAL_R = (373, 113), 0.55
DIP_R, DIP_AT = 0.135, 0.30         # the finger dip and how far out it sits
WINDOW = (126, 66, 296, 142)        # the display
DIGIT = (46, 62)                    # one digit's frame
DIGITS = [(142 + 46 * i, 73) for i in range(3)]
PEAK, BEAT = (190, 158), (238, 158)

ROWS4 = [114, 198, 283, 368]        # four knobs in a column
KNOB_COLS = [(506, ROWS4), (720, ROWS4), (826, [111, 190, 292, 372])]


def panel_knobs():
    out = {"volume": (*VOLUME, "small")}
    for (x, ys), ids in zip(KNOB_COLS, panel.PANEL_COLS[1:]):
        for pid, y in zip(ids, ys):
            out[pid] = (x, y, "knob")
    return out


PANEL_FRAMES = [(22, 56, 444, 350)]         # the frame of the four Q-Links on the teal corner; the other columns: round their cells
PANEL_LEDS = {                      # name -> (x, y) of each lamp, top one first
    "orig": [(569, 210)], "motion": [(884, y) for y in (392, 411)],
    "row": [(ROW_LED, MATRIX_Y + MATRIX_PITCH * i) for i in range(5)], "peak": [PEAK], "beat": [BEAT],
}

# ---- the read-out and the bar lamps: under the panel, or in the corner of the GRID pages -----------------------------------------
INFO = (460, 429, 868, 467)         # the small window with words
GRID_INFO = (26, 436, 524, 476)


def info(name):
    return GRID_INFO if name.startswith("GRID") else INFO


def bars(name):                     # playing (green), shown (red)
    dx, dy = (222, 67) if name.startswith("GRID") else (0, 0)
    return [[(x + dx, y + dy) for x in (168, 184, 200, 216)] for y in (439, 455)]


# ---- the STEPS and SONG pages: a row of keys that choose what the faders are, sixteen faders over the sixteen keys --------------------
LANE_T1, LANE_T2, LANE_H = 60, 112, 44


def lane_rects(name):
    if name == "SONG":
        return [(int(KEY0 + 145.5 * i), LANE_T1, int(KEY0 + 145.5 * (i + 1)) - 7, LANE_T1 + LANE_H) for i in range(3)]
    a = [(int(KEY0 + 97 * i), LANE_T1, int(KEY0 + 97 * (i + 1)) - 7, LANE_T1 + LANE_H) for i in range(4)]
    n = len(panel.LANES) - 4
    b = [(int(KEY0 + 1164.0 / n * i), LANE_T2, int(KEY0 + 1164.0 / n * (i + 1)) - 7, LANE_T2 + LANE_H) for i in range(n)]
    return a + b


def grow(q, d=3):
    return (q[0] - d, q[1] - d, q[2] + d, q[3] + d)


STEPS_KEYS = {"km": ((706, LANE_T1, 774, LANE_T1 + LANE_H), "tab"), "mute": ((886, LANE_T1, 954, LANE_T1 + LANE_H), "tab"),
              "prev": ((972, LANE_T1, 1022, LANE_T1 + LANE_H), "tab"), "next": ((1202, LANE_T1, 1252, LANE_T1 + LANE_H), "tab")}
STEPS_LEDS = {"motion": [(790, 71), (790, 93)]}
LAST_STEP = (488, 57, 700, 107)     # a small knob, its name and value
LAST_KNOB = (516, 84)
PART_NAME = (1031, 63, 1193, 101)   # the glass with the part's name
SONG_KEYS = {"song": ((KEY0 + 470, LANE_T1, KEY0 + 600, LANE_T1 + LANE_H), "tab"), "stop": ((1066, LANE_T1, 1150, LANE_T1 + LANE_H), "black"),
             "play": ((1164, LANE_T1, 1252, LANE_T1 + LANE_H), "black")}


def fader_top(name):
    return 116 if name == "SONG" else 164


FADER_B = 420
VALUE_H = 30                        # the little window over each fader
CAP_W, CAP_H = 46, 30


def fader_cell(name, k):
    x = step_x(k)
    return (int(round(x - 3)), fader_top(name), int(round(x + PITCH - 3)), FADER_B)


def fader_track(name, k):           # where the cap travels
    x0, y0, x1, y1 = fader_cell(name, k)
    cx = int(round(step_x(k) + KEY_W / 2.0))
    return (cx - CAP_W // 2, y0 + VALUE_H + 8, CAP_W, y1 - y0 - VALUE_H - 14)


def fader_window(name, k):
    cx = int(round(step_x(k) + KEY_W / 2.0))
    y0 = fader_top(name)
    return (cx - 33, y0 + 2, cx + 33, y0 + 2 + VALUE_H)


def fader_frames(name):             # the four dark beds the faders stand in
    out = []
    for g in range(4):
        a, b = fader_cell(name, 4 * g), fader_cell(name, 4 * g + 3)
        out.append((a[0] + 1, a[1] - 2, b[2] - 1, b[3] + 1))
    return out


# ---- the GRID pages: a row of sixteen cells for each part, and the chosen part's knobs under them ------------------------------------
GRID_T, GRID_B = 56, 428
CELL_X0, CELL_P, CELL_W = 97, 72, 64      # whole pixels, so that one picture serves every cell; a wider gap after each beat
HEAD_H = 7                          # the running light under a row


def grid_rows(name):                # which parts, 0-based
    return list(range(6)) if name == "GRID 1" else list(range(6, 11))


def row_pitch(name):
    return (GRID_B - GRID_T) // len(grid_rows(name))


def cell_x(k):
    return CELL_X0 + CELL_P * k + 3 * (k // 4)


def cell_rect(name, r, k):
    y, h = GRID_T + row_pitch(name) * r, row_pitch(name)
    return (cell_x(k), y + 5, cell_x(k) + CELL_W, y + h - HEAD_H - 7)


def cell_touch(name, r, k):
    y = GRID_T + row_pitch(name) * r
    return (cell_x(k) - 4, y + 1, cell_x(k) + CELL_P - 4, y + row_pitch(name) - 1)


def head_rect(name, r):             # the running light's strip
    y = GRID_T + row_pitch(name) * (r + 1) - HEAD_H - 1
    return (cell_x(0) - 4, y, cell_x(15) + CELL_P - 4, y + HEAD_H)


def grid_beds(name):
    out = []
    for g in range(4):
        out.append((cell_x(4 * g) - 5, GRID_T, cell_x(4 * g + 3) + CELL_W + 5, GRID_T + row_pitch(name) * len(grid_rows(name))))
    return out


def grid_name(name, r):
    y, h = GRID_T + row_pitch(name) * r, row_pitch(name)
    return (24, y + 5, 86, y + h - 9)


GRID_KEYS = {
    "rec": ((34, 492, 104, 538), "black"), "stop": ((118, 492, 188, 538), "black"), "play": ((202, 492, 282, 538), "black"),
    "left": ((318, 497, 372, 533), "rubber"), "right": ((456, 497, 510, 533), "rubber"),
    "mutek": ((34, 560, 144, 606), "tab"), "solo": ((156, 560, 266, 606), "tab"), "roll": ((278, 560, 388, 606), "tab"), "follow": ((400, 560, 510, 606), "tab"),
}
GRID_TOUCH = {
    "rec": (26, 482, 111, 548), "stop": (112, 482, 195, 548), "play": (196, 482, 292, 548), "left": (308, 484, 378, 546), "right": (450, 484, 520, 546),
    "mutek": (29, 552, 149, 614), "solo": (151, 552, 271, 614), "roll": (273, 552, 393, 614), "follow": (395, 552, 515, 614),
}
GK_X0, GK_P, GK_Y = 538, 180, [482, 570]


def grid_cell(c, r):                # a knob of the chosen part with its name and value
    return (GK_X0 + GK_P * c, GK_Y[r] - 46, GK_X0 + GK_P * (c + 1) - 4, GK_Y[r] + 42)


def grid_knob(c, r):
    return (GK_X0 + GK_P * c + 40, GK_Y[r] + 2)


# ---- the MIX page: four modules, each a column of four knobs with their values ----------------------------------------------------
MIX_TITLES = ["PARTS 1 TO 4", "PARTS 5 TO 7A", "7B, SLICE, ACCENT", "MASTER & DELAY"]
MIX_NAMES = [["Part 1", "Part 2", "Part 3", "Part 4"], ["Part 5", "Part 6A", "Part 6B", "Part 7A"], ["Part 7B", "Slice", "Accent", "Tune All"],
             ["Volume", "Swing", "Depth", "Time"]]
MIX_Y = [142, 268, 394, 520]


def mix_box(c):
    w = (W - 36 - 3 * 8) / 4.0
    x = 18 + c * (w + 8)
    return (int(round(x)), 54, int(round(x + w)), H - 18)


def mix_side(c, r):                 # what stands to the right of a knob
    if c < 2 or (c == 2 and r < 2):
        return "strip"              # pan and mute
    return {(2, 2): "mute", (3, 1): "fxmot", (3, 2): "dsync", (3, 3): "dmot"}.get((c, r))


def mix_cell(c, r):
    x0, _, x1, _ = mix_box(c)
    return (x0 + 5, MIX_Y[r] - 60, x1 - 4 if mix_side(c, r) is None else x0 + 198, MIX_Y[r] + 60)


def mix_knob(c, r):
    return (mix_box(c)[0] + 54, MIX_Y[r] + 4)


def mix_pan(c, r):
    return (mix_box(c)[0] + 230, MIX_Y[r] - 22)


def mix_pan_cell(c, r):
    x0, _, x1, _ = mix_box(c)
    return (x0 + 201, MIX_Y[r] - 60, x1 - 4, MIX_Y[r] + 7)


def mix_level(c, r):
    return panel.MIX_COLS[c][r]


def mix_keys():
    out = {}
    for c in range(4):
        for r in range(4):
            side, x0, y = mix_side(c, r), mix_box(c)[0], MIX_Y[r]
            if side == "strip":
                out[mix_level(c, r).replace("level", "mute")] = ((x0 + 208, y + 13, x0 + 292, y + 49), "tab")
            elif side == "mute":
                out["ac_mute"] = ((x0 + 208, y - 14, x0 + 292, y + 26), "tab")
            elif side:
                out[side] = ((x0 + 208, y - 14, x0 + 292, y + 26), "tab")
    return out


def mix_touch(name, q):
    if name in ("ac_mute", "fxmot", "dsync", "dmot"):
        return (q[0] - 7, q[1] - 14, q[2] + 8, q[3] + 14)
    return (q[0] - 7, q[1] - 5, q[2] + 8, q[3] + 10)


MIX_LEDS = {}


# ---- page by page ----------------------------------------------------------------------------------------------------------------
def keys(name):
    """Everything on a page that is pressed: name -> (rect, kind)."""
    if name == "MIX":
        return mix_keys()
    if name.startswith("GRID"):
        out = dict(GRID_KEYS)
        for r, p in enumerate(grid_rows(name)):
            out["pk%d" % (p + 1)] = (grid_name(name, r), "tab")
            for k in range(16):
                out["g%d_%d" % (p + 1, k + 1)] = (cell_rect(name, r, k), "cell")
        return out
    out = dict(SELECT)
    out.update(STEPS)
    if name == "PANEL":
        out.update(FIELD_KEYS)
        out.update(PART_KEYS)
        return out
    out.update({"lane%d" % i: (q, "tab") for i, q in enumerate(lane_rects(name))})
    if name == "SONG":
        for k in ("keyb", "shift"):
            del out[k]
        out.update(SONG_KEYS)
    else:
        out.update(STEPS_KEYS)
    return out


def touches(name):
    if name == "MIX":
        return {k: mix_touch(k, q) for k, (q, _) in mix_keys().items()}
    if name.startswith("GRID"):
        out = dict(GRID_TOUCH)
        for r, p in enumerate(grid_rows(name)):
            q = cell_touch(name, r, 0)
            out["pk%d" % (p + 1)] = (18, q[1], q[0] - 1, q[3])
        return out
    out = dict(STEP_TOUCH)
    out.update(SELECT_TOUCH)
    if name == "PANEL":
        out.update(FIELD_TOUCH)
        out.update(PART_TOUCH)
        return out
    out.update({"lane%d" % i: grow(q) for i, q in enumerate(lane_rects(name))})
    if name == "SONG":
        for k in ("keyb", "shift"):
            del out[k]
        out.update({k: grow(q) for k, (q, _) in SONG_KEYS.items()})
    else:
        out.update({k: grow(q) for k, (q, _) in STEPS_KEYS.items()})
        out["km"] = (703, 57, 880, 107)
    return out


def knobs(name):
    """(x, y, kind) of every knob a page shows."""
    if name == "PANEL":
        return panel_knobs()
    if name == "MIX":
        out = {mix_level(c, r): (*mix_knob(c, r), "knob") for c in range(4) for r in range(4)}
        out.update({mix_level(c, r).replace("level", "pan"): (*mix_pan(c, r), "mini") for c in range(4) for r in range(4) if mix_side(c, r) == "strip"})
        return out
    if name.startswith("GRID"):
        return {panel.GRID_COLS[c][r]: (*grid_knob(c, r), "knob") for c in range(4) for r in range(2)}
    if name == "SONG":
        return {}
    return {"e_len": (*LAST_KNOB, "mini")}


def lamps(name):
    return {"PANEL": PANEL_LEDS, "STEPS": STEPS_LEDS, "MIX": MIX_LEDS}.get(name, {})


def glasses(name):
    """The small dark windows of a page."""
    out = [] if name == "MIX" else [info(name)]
    if name == "PANEL":
        out += [SAMPLE_NAME, FX_NAME]
    if name == "STEPS":
        out.append(PART_NAME)
    return out


def pad_tiles():
    """PADS: six across, two down; a tile a sound and the last one Reset All. [(tile rectangle, glass rectangle)]"""
    out = []
    for n in range(11):
        x, y = 38 + 202 * (n % 6), 140 + 226 * (n // 6)
        out.append(((x, y, x + 194, y + 200), (x + 14, y + 96, x + 180, y + 178)))
    return out


def slug(name):
    return name.lower().replace(" ", "")
