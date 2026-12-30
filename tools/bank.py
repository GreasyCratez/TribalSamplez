"""The factory patterns: python tools/bank.py [--no-level]   writes src/ts_factory.h

A part's steps are one letter each, "|" is only for the eye:

    .  rest      x  a hit      X  a hard one      o  a soft one      -  a ghost      2 3 4 6 8  a roll of so many      ?  a hit that comes half the time

"..x. x4" in a list of lines repeats a line four times. tune: part -> semitones, one for each hit in turn. Motion: part -> {knob: 0..127 or None, step by step}.
Every pattern here is our own; none is taken from a record or from another machine's memory.
"""
import json
import math
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_content  # noqa: E402
import panel  # noqa: E402

root = Path(__file__).resolve().parents[1]
LEVELS = root / "tools/bank_levels.json"
PART = [q[0] for q in panel.PARTS] + ["ac"]
KNOB = [k[0] for k in panel.KNOBS]
SMOOTH, TRIG = 1, 2
REV, FLA, PHA, RING, PIT, COMP, DIST, DEC, ISO, FIL, WAH = range(11)
LEVEL = {"x": 100, "X": 127, "o": 72, "-": 46, "?": 92}
ROLL = {"2": 1, "3": 2, "4": 3, "6": 4, "8": 5}
PATTERNS = []


def slot(name):
    """The slot a new project has this sound in."""
    return make_content.PRELOAD.index(name)


def bits(c, tune, accent):
    if c == ".":
        return None
    level = {"x": 127, "o": 70}[c] if accent else LEVEL.get(c, 92)
    return 1 | level << 1 | (tune + 24) << 8 | ROLL.get(c, 0) << 14 | (5 if c == "?" else 10) << 17


def track(text):
    out = ""
    for line in text.strip().splitlines():
        m = re.fullmatch(r"(.*?)(?:\s+x(\d))?", line.strip())
        s = re.sub(r"[ |]", "", m[1])
        assert len(s) % 16 == 0 or len(s) < 16, line
        out += s * int(m[2] or 1)
    assert len(out) <= 64, (len(out), text)
    return out


def ramp(a, b, n):
    return [int(round(a + (b - a) * i / (n - 1))) for i in range(n)]


def wave(a, b, n, turns=1.0):
    return [int(round((a + b) / 2 - (b - a) / 2 * math.cos(2 * math.pi * turns * i / n))) for i in range(n)]


def pattern(name, sounds, steps, tune=None, moves=None, delay=None, effect=None, **both):
    """sounds: part -> its knobs ("s" = the sound's name); steps: part -> its letters; moves: part -> ({knob: values}, how);
    delay, effect: {ddep/dtime or edit1/edit2: values}"""
    sound, out, lanes = dict(both), [], []
    texts = {k: track(v) for k, v in steps.items()}
    longest = max(len(t) for t in texts.values())
    for i, pre in enumerate(PART):
        t = texts.get(pre, "")
        sound["acclen" if pre == "ac" else pre + "_len"] = len(t) or longest
        n = 0
        for at, c in enumerate(t):
            tt = (tune or {}).get(pre)
            b = bits(c, tt[n % len(tt)] if tt else 0, pre == "ac")
            if b is not None:
                out.append((i, at, b))
                n += 1
        for k, v in sounds.get(pre, {}).items():
            if k == "s":
                sound[pre + "_smp"] = slot(v)
            else:
                sound[pre + "_" + k] = v
    for pre, (d, how) in (moves or {}).items():
        sound[pre + "_mot"] = how
        for k, v in d.items():
            lanes.append((PART.index(pre) * len(KNOB) + KNOB.index(k), v))
    if delay:
        sound["dmot"] = 1
        lanes += [(10 * len(KNOB) + ("ddep", "dtime").index(k), v) for k, v in delay.items()]
    if effect:
        sound["fxmot"] = 1
        lanes += [(10 * len(KNOB) + 2 + ("edit1", "edit2").index(k), v) for k, v in effect.items()]
    for k, v in sound.items():
        q = panel.params[panel.ID[k]]
        assert q["group"] == "sound" and q["lo"] <= v <= q["hi"], (name, k, v)
    lanes = [(m, [0 if x is None else 1 + max(0, min(127, int(x))) for x in (list(v) * 64)[:64]]) for m, v in lanes]
    PATTERNS.append(dict(name=name, sound=sound, steps=out, moves=lanes))


def mix(a, **b):
    return dict(a, **b)


def kit(p1="Kick Punch", p2="Snare Wide", p3="Hat Closed", p4="Hat Open", p5="Clap Room", p6a="Tom Low", p6b="Tom High", p7a="Wood Tap", p7b="Conga Bop", sl="Loop Strut 100bpm", **more):
    names = dict(p1=p1, p2=p2, p3=p3, p4=p4, p5=p5, p6a=p6a, p6b=p6b, p7a=p7a, p7b=p7b, sl=sl)
    return {k: dict({"s": v}, **more.get(k, {})) for k, v in names.items()}


def fx(kind, e1, e2, *parts):
    d = dict(fxtype=kind, edit1=e1, edit2=e2)
    d.update({p + "_fx": 1 for p in parts})
    return d


FOUR = "x... x... x... x..."
BACK = ".... x... .... x..."
EIGHTS = "x.o. x.o. x.o. x.o."
OFFS = "..x. ..x. ..x. ..x."

pattern("Init", kit(), dict(p1=FOUR, p2=BACK, p3=EIGHTS, ac="x... .... x... ...."), **fx(REV, 40, 60, "p2"))
pattern("Teal Street", kit(), dict(p1="x... x... x... x..o\nx... x... x..x x.o.", p2=BACK + " x2", p3="xoxo xoxo xoxo xox2 x2", p4=OFFS + " x2",
        p7b="..x. .x.. ..x. .o.. x2", ac="x... ..x. x... ..x. x2"), swing=55, ddep=18, dtime=42, **fx(REV, 45, 55, "p2", "p7b"))
pattern("Paper Kite", kit(p1="Kick Soft", p2="Rim Tick", p7a="Wood Tap", p7b="Conga Bop"), dict(p1="x..x ..x. x..x ....", p2="..x. .x.. ..x. .x.o",
        p3="o.o. o.o. o.o. o.oo", p7a="...x .... .x.. ....", p7b=".x.. x... ...x ..x.", ac="x... .... x... ...."), tune=dict(p7a=[0, 5], p7b=[0, -3, 2]),
        swing=58, ddep=30, dtime=76, **fx(FLA, 30, 40, "p7a", "p7b"))
pattern("Copper Stairs", kit(p1="Kick Hard", p2="Snare Snap", p5="Clap Short"), dict(p1="x.x. .... ..xx ....\nx.x. .... ..x. .x..", p2=".... x..x .x.. x..x\n.... x..x .x.. ..x.",
        p3="xxxx xxxx xxxx xxxx x2", p5=BACK + " x2", ac="x... x... x... x... x2"), **fx(COMP, 80, 20, "p1", "p2", "p3", "p5"))
pattern("Low Tide", kit(p1="Kick Deep", p2="Snare Dry", p4="Hat Soft", sl="Loop Strut 100bpm"), dict(p1="x... .... ..x. ....\nx... .... .x.. ..x.", p2=".... .... x... .... x2",
        p4="..x. ..x. ..x. ..xo x2", p6a="...x .... .x.. ..x. x2", ac="x... x... .... x... x2"), tune=dict(p6a=[-5, -7, -2]), ddep=56, dtime=110, swing=53, **fx(PHA, 20, 90, "p4", "p6a"))
pattern("Loop The Loop", kit(), dict(sl="xxxx xxxx xxxx xxxx", p1=FOUR, ac="x... .... x... ...."), **fx(ISO, 64, 64, "sl"))
pattern("Chop Shop", kit(), dict(sl="x.xx .xx. xx.x x.xx\nx.xx .xx. x2x. xxx2", p1="x... .... x... ....  x2", p2=BACK + " x2", ac="x... ..x. x... ..x. x2"),
        tune=dict(sl=[0, 0, 0, 0, 0, 0, 0, 5]), slices=16, sens=60, **fx(COMP, 70, 30, "sl"))
pattern("Haze Window", kit(sl="Loop Strut 100bpm"), dict(sl="xxxx xxxx xxxx xxxx x2", p4=".... .... .... ..x.\n.... .... .... ....", p7a="..x. .... ...x .... x2",
        ac="x... .... x... .... x2"), slices=16, sens=40, ddep=34, dtime=80, **fx(FIL, 80, 60, "sl"), effect=dict(edit1=wave(48, 118, 64)))
pattern("Run Club", kit(sl="Loop Run 125bpm", p1="Kick Deep"), dict(sl="xxxx xxxx xxxx xxxx", p1=FOUR, p5=BACK, p7b="x..x ..x. .x.. x.x.", ac="..x. ..x. ..x. ..x."),
        slices=16, **fx(FLA, 20, 80, "sl"))
pattern("Backwards Glance", kit(p2="Snare Wide", p3="Hat Tight"), dict(p1="x... ..x. x... ....  x2", p2=BACK + " x2", p3=EIGHTS + " x2", p4="x... .... .... ....  x2",
        p6b="..x. .... ..x. .x.. x2", ac="x... x... x... x... x2"), p4_rev=1, p6b_rev=1, ddep=24, dtime=42, **fx(REV, 70, 70, "p4", "p6b"))
pattern("Glass Hours", kit(p7a="Stab Minor", p7b="Conga Bop", p1="Kick Soft", p2="Rim Tick"),
        dict(p1="x... .... x... ....  x2", p2=".... x... .... x...  x2", p7a="x..x ..x. ...x ..x.\n.x.. x... x..x .x..", p3=OFFS + " x2", ac="x... .... x... .... x2"),
        tune=dict(p7a=[0, 3, 7, 10, 12, 7, 5, 3]), ddep=50, dtime=110, **fx(REV, 90, 75, "p7a"))
pattern("Triple Scoop", kit(p3="Shaker"), dict(p1="x.....x..x..", p2="...x.....x..", p3="xoxxoxxoxxox", p7b=".xx...x..xx.", ac="x..x..x..x.."), scale=2, ddep=14, dtime=42,
        **fx(COMP, 60, 40, "p1", "p2"))
pattern("Robot Parade", kit(p1="Kick Hard", p2="Clap Short", p6a="Tom Low"), dict(p1=FOUR, p2=BACK, p3="xxx. xxx. xxx. xx3.", p6a="..x. ..x. ...x .x..", ac="..x. .... ..x. ...."),
        tune=dict(p6a=[0, 0, -12, 7]), **fx(RING, 56, 80, "p6a", "p3"))
pattern("Rust Elevator", kit(p1="Kick Punch", p7b="Bass Round"), dict(p1="x... ..x. x... x...", p2=BACK, p3=EIGHTS, p7b="x..x ..x. .x.. x.x.", ac="x... ...x .... x..."),
        tune=dict(p7b=[0, 0, 3, 5, 0, -2]), **fx(DIST, 70, 55, "p7b"))
pattern("Eight Bit Rain", kit(p2="Snare Snap", p3="Hat Tight"), dict(p1="x..x .... x.x. ....", p2=BACK, p3="x.xx x.xx x.xx x4xx", p7a="..x. .x.. ...x ..x.", ac="x... .... x... ...."),
        tune=dict(p7a=[12, 7, 15, 3]), swing=56, **fx(DEC, 70, 60, "p3", "p7a", "p2"), effect=dict(edit1=wave(40, 100, 64)))
pattern("Heavy Lorry", kit(p1="Kick Deep", p2="Snare Dry", p7b="Bass Round"), dict(p1="X... .... X... .... x2", p2=".... .... x... ....  x2", p3="x.x. x.x. x.x. x.x. x2",
        p7b="x... ...x ..x. ...x x2", ac="x... x... x... x... x2"), tune=dict(p7b=[-5, -5, -2, 0]), trans=-2, **fx(DIST, 50, 60, "p1", "p7b"))
pattern("Skip Rope", kit(p3="Hat Soft", p5="Clap Short"), dict(p1="x.x. ...x .x.. ....\nx.x. ...x .x.. x...", p5=BACK + " x2", p3="xxxx xxxx xxxx xxxx x2",
        p7b=".... ..x. .... ..x. x2", ac="x.x. .x.. x.x. .x.. x2"), swing=64, ddep=16, dtime=25, **fx(REV, 35, 50, "p5"))
pattern("Half Moon", kit(p1="Kick Soft", p2="Snare Wide", sl="Loop Run 125bpm"), dict(p1="x... .... .... ....  x2", p2=".... .... x... ....  x2", sl="x.x. x.x. x.x. x.x. x2",
        p4=OFFS + " x2", ac="x... .... x... .... x2"), p1_pitch=-13, slices=16, ddep=36, dtime=80, **fx(PIT, 39, 96, "sl"))
pattern("Wah Alley", kit(p7b="Stab Minor", p1="Kick Punch"), dict(p1="x... ..x. ..x. ....", p2=BACK, p3="xoxo xoxo xoxo xoxo", p7b="..x. .x.. ..x. ..xx", ac="x... ..x. x... ..x."),
        tune=dict(p7b=[0, 0, 5, 3, 0]), swing=56, **fx(WAH, 64, 60, "p7b"))
pattern("Tin Orchard", kit(p6a="Wood Tap", p6b="Conga Bop", p7a="Rim Tick", p7b="Shaker"), dict(p1="x... .... x... ....", p6a="x.x. .xx. x.x. .x..", p6b=".x.x x..x .x.x x..x",
        p7a="...x ...x ...x ..x.", p7b="xxxx xxxx xxxx xxxx", ac="x..x ..x. x..x ..x."), tune=dict(p6a=[0, -4, 3], p6b=[0, 2, -5]), swing=54, **fx(REV, 30, 45, "p6a", "p6b"))
pattern("Midnight Bakery", kit(p1="Kick Deep", p2="Clap Room", sl="Loop Strut 100bpm"), dict(p1="x... x... x... x... x2", p2=BACK + " x2", sl="..xx ..xx ..xx ..xx\n..xx ..xx x.x. xxxx",
        p4=OFFS + " x2", ac="x... ..x. x... ..x. x2"), sens=70, ddep=26, dtime=42, **fx(PHA, 40, 70, "sl"))
pattern("Cold Start", kit(p1="Kick Hard", p3="Hat Tight"), dict(p1="x... x... x... x... x2", p3="..x. ..x. ..x. ..x. x2", p2=".... .... .... ....\n.... .... .... x4x4",
        p6b=".... .... ..x. .... x2", ac="x... x... x... x... x2"), moves=dict(p1=(dict(filter=ramp(50, 127, 64)), SMOOTH)), **fx(REV, 55, 55, "p6b"))
pattern("Slow Ferry", kit(p1="Kick Soft", p2="Snare Dry", p7b="Bass Round"), dict(p1="x..o .... ..x. .o..\nx... ...x ..xo ....", p2=".... X... .-.. X..-\n.... X..- .-.. X.-.",
        p3="x.xo x.xo x.xo x.x2 x2", p7b="x... .... ..x. .... x2", ac="x... x... ..x. x... x2"), swing=62, ddep=20, dtime=59, **fx(COMP, 55, 60, "p1", "p2", "p3"))
pattern("Pocket Storm", kit(p2="Snare Snap", p3="Hat Closed"), dict(p1="x..x .... x... .x..", p2=BACK, p3="x2xx 4xx2 xx3x x846", p5=".... .... .... x.x.", ac="x... x... x... x..."),
        scale=1, **fx(FLA, 64, 90, "p3"))
pattern("Radio Attic", kit(sl="Loop Run 125bpm", p1="Kick Punch"), dict(sl="x.x. xx.x .x.x x.x. x2", p1="x... .... x... .... x2", p7a="...x .... ..x. .... x2", ac="x... .... x... .... x2"),
        sl_filter=92, **fx(DEC, 40, 40, "sl"), ddep=20, dtime=42)
pattern("Lantern Walk", kit(p7a="Stab Minor", p1="Kick Soft", p6a="Tom Low"), dict(p1="x... ..x. .... x...", p6a=".... x... ..x. ....", p6b="..x. .... .x.. ..x.",
        p7a="x... .... .... ....\n.... .... x... ....", p4=OFFS + " x2", ac="x... .... x... .... x2"), tune=dict(p6b=[0, -5], p7a=[0, -5]), ddep=44, dtime=93, **fx(REV, 80, 60, "p7a", "p6a"))
pattern("Gutter Funk", kit(p1="Kick Punch", p2="Snare Dry", p7b="Bass Round"), dict(p1="x.x. .... ..x. .x..", p2=".... x..o .o.. x..o", p3="xoxx xoxx xoxx xox3",
        p7b="x..x ..x. ..x. x.x.", ac="x... x... ..x. x..."), tune=dict(p7b=[0, 12, 0, 10, 7, 0]), swing=59, **fx(FIL, 58, 90, "p7b"), effect=dict(edit1=wave(40, 90, 64, 4)))
pattern("Fairground", kit(p7b="Stab Minor", p5="Clap Short"), dict(p1=FOUR, p5=BACK, p3=OFFS, p7b="x.x. x.x. x.x. x.x.", ac="x... x... x... x..."),
        tune=dict(p7b=[0, 4, 7, 12, 5, 9, 7, 4]), p7b_end=40, ddep=28, dtime=25, **fx(FLA, 40, 30, "p7b"))
pattern("Iron Sleep", kit(p1="Kick Deep", p2="Snare Wide", p4="Crash Mist"), dict(p1="x... .... .... ..x.\n.... ..x. .... ....", p2=".... .... x... .... x2",
        p4="x... .... .... ....\n.... .... .... ....", p6a=".... .... .... .x.x x2", ac="x... .... x... .... x2"), trans=-3, ddep=48, dtime=84, **fx(REV, 100, 80, "p2", "p4"))
pattern("Kettle On", kit(p3="Shaker", p2="Rim Tick"), dict(p1="x..x ..x. x..x ..x.", p2="..x. ..x. .x.. .x..", p3="xxxx xxxx xxxx xxxx", p7b="x.x. .x.x ..x. x..x", ac="x... x... x... x..."),
        tune=dict(p7b=[0, 0, 7, -2]), moves=dict(p7b=(dict(pan=wave(10, 118, 64, 4)), SMOOTH)), **fx(ISO, 40, 70, "p3", "p7b"))
pattern("Door Knocker", kit(p1="Kick Hard", p2="Clap Room", p7a="Wood Tap"), dict(p1="x..x ..x. x... .x..", p2=BACK, p3=EIGHTS, p7a="..xx .... .xx. ....", ac="x..x x... x... x..."),
        tune=dict(p7a=[-7, -5, 0, -2]), swing=57, ddep=22, dtime=33, **fx(COMP, 75, 25, "p1", "p2", "p7a"))
pattern("Last Tram", kit(p1="Kick Punch", p2="Snare Snap", sl="Loop Strut 100bpm"), dict(p1=FOUR + " x3\nx... x... x.x. x.xx", p2=BACK + " x4", p3="xoxo xoxo xoxo xoxo x4",
        p4=OFFS + " x4", sl=".... .... .... .... x3\nxxxx xxxx xxxx xxxx", ac="..x. ..x. ..x. ..x. x4"), ddep=14, dtime=42, **fx(FIL, 100, 30, "sl", "p3"),
        effect=dict(edit1=[127] * 32 + ramp(127, 50, 32)))


def write(level=True):
    trims = json.loads(LEVELS.read_text()) if level and LEVELS.exists() else {}
    c = json.dumps
    out = ["// Written by tools/bank.py: do not edit.", "#pragma once", "#include <cstdint>", "namespace ts {",
           "struct FacSet { int sound; float value; }; struct FacStep { uint8_t part, at; uint32_t bits; }; struct FacMove { uint8_t lane, v[64]; };",
           "struct Factory { const char* name; const FacSet* set; int sets; const FacStep* step; int steps; const FacMove* move; int moves; };"]
    rows = []
    for i, p in enumerate(PATTERNS):
        s = dict(p["sound"])
        for k, t in trims.get(p["name"], {}).items():       # the Level knob is squared: 40 dB a decade
            s[k] = int(round(max(6.0, min(127.0, s.get(k, 100) * 10 ** (t / 40)))))
        out.append("inline constexpr FacSet kSet%d[] = {%s};" % (i, ", ".join("{%d, %d}" % (panel.SOUND.index(panel.ID[k]), v) for k, v in s.items())))
        out.append("inline constexpr FacStep kStep%d[] = {%s};" % (i, ", ".join("{%d, %d, 0x%x}" % q for q in p["steps"])))
        if p["moves"]:
            out.append("inline constexpr FacMove kMove%d[] = {%s};" % (i, ", ".join("{%d, {%s}}" % (m, ", ".join(map(str, v))) for m, v in p["moves"])))
        rows.append("    {%s, kSet%d, %d, kStep%d, %d, %s, %d}," % (c(p["name"]), i, len(s), i, len(p["steps"]), "kMove%d" % i if p["moves"] else "nullptr", len(p["moves"])))
    out += ["constexpr int kFactoryCount = %d;" % len(PATTERNS), "inline constexpr Factory kFactory[kFactoryCount] = {"] + rows + ["};", "}  // namespace ts"]
    (root / "src/ts_factory.h").write_text("\n".join(out) + "\n", encoding="utf-8")
    assert len({p["name"] for p in PATTERNS}) == len(PATTERNS) and max(len(p["name"]) for p in PATTERNS) <= 18
    print("bank: %d patterns, %d steps, %d motion lanes%s" % (len(PATTERNS), sum(len(p["steps"]) for p in PATTERNS), sum(len(p["moves"]) for p in PATTERNS),
                                                            ", levelled" if trims else ""))


if __name__ == "__main__":
    write("--no-level" not in sys.argv)
