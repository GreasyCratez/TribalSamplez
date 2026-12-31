"""The one contract of Tribal Samplez: the parameter list (order and ids are permanent once released), the pages with their Q-Links, and
src/ts_params.h for the engine. tools/make_skin.py and tools/bank.py import it.

    python tools/panel.py        writes src/ts_params.h and refreshes plugin.json
"""
import json
import pathlib

VERSION = "0.1.2"
UID = "TrSm"
DESCRIPTION = (
    "Twelve-part sample drum machine with a 64-step sequencer: nine one-shot parts for your own WAV files, a slice part that cuts a loop over the "
    "steps and follows the tempo, and an accent part. Pitch, filter, level, pan, start, end, reverse and roll per part, eleven insert effects, "
    "a cross-fed delay, motion sequences, resampling of its own output, 64 patterns and a song. About forty sounds of our own come with it."
)
root = pathlib.Path(__file__).resolve().parents[1]

params = []     # dicts in order


def add(pid, name, lo, hi, val, kind="float", unit="", dec=0, choices=None, group="global", auto=True):
    params.append(dict(id=pid, name=name, lo=lo, hi=hi, val=val, kind=kind, unit=unit, dec=dec, choices=choices, group=group, auto=auto))


def choice(pid, name, opts, index=0, **k):
    add(pid, name, 0, len(opts) - 1, index, "choice", choices=opts, **k)


def tap(pid, name):
    """A key that acts once: any change of its value is a press."""
    add(pid, name, 0, 1, 0, "bool")


SCALES = ["16 x 1/16", "16 x 1/32", "12 x Triplet", "12 x 16T"]
MODES = ["Pattern", "Song", "Global", "MIDI"]
NOTES = ["Pads", "Classic", "Chromatic", "Patterns", "Mutes"]
MOTION = ["Off", "Smooth", "Trig Hold"]
OFFON = ["Off", "On"]
FXTYPES = ["Reverb", "Fla/Chorus", "Phaser", "Ring Mod", "Pitch Shft", "Compressor", "Distortion", "Decimator", "Isolator", "Res Filter", "Wah"]
TIMES = ["1/4", "1/3", "1/2", "2/3", "3/4", "1", "1.33", "1.5", "2", "2.5", "3", "4", "5", "6", "7", "8"]
ROLLS = ["1", "2", "3", "4", "6", "8"]
ROLLTYPES = ["2", "3", "4"]
SLOTS = 32
# the ten parts that sound: prefix, name on the panel, short name, its own defaults
PARTS = [(pre, "Part " + n, n, dict(smp=slot)) for pre, n, slot in
         (("p1", "1", 1), ("p2", "2", 5), ("p3", "3", 11), ("p4", "4", 13), ("p5", "5", 9), ("p6a", "6A", 17), ("p6b", "6B", 18), ("p7a", "7A", 19), ("p7b", "7B", 20))]
PARTS.append(("sl", "Slice", "SL", dict(smp=23)))
ALL = [q[1] for q in PARTS] + ["Accent"]
KNOBS = [("pitch", "Pitch", -64, 63, 0), ("filter", "Filter", 0, 127, 127), ("level", "Level", 0, 127, 100), ("pan", "Pan", -64, 63, 0),
         ("start", "Start", 0, 127, 0), ("end", "End", 0, 127, 127), ("rev", "Reverse", None, None, 0), ("fx", "Effect", None, None, 0)]
STEP_LANES = ["Level", "Pitch", "Roll", "Chance"]
LANES = STEP_LANES + [k[1] for k in KNOBS] + ["Dly Depth", "Dly Time", "FX Edit 1", "FX Edit 2"]
SLANES = ["Pattern", "Repeats", "Tune Ofs"]

# ---- the whole machine ------------------------------------------------------------------------------------------------------
add("volume", "Volume", 0, 100, 56, unit="%")
add("pattern", "Pattern", 1, 64, 1, "int")
add("tempo", "Tempo", 19, 300, 19, "int")                                  # 19 = the MPC's tempo
add("swing", "Swing", 50, 75, 50, "int", "%", group="sound")
choice("scale", "Scale", SCALES, group="sound")
add("trans", "Tune All", -24, 24, 0, "int", "st", group="sound")
add("ddep", "Delay Depth", 0, 127, 0, "int", group="sound")
add("dtime", "Delay Time", 0, 127, 76, "int", group="sound")
add("dsync", "Delay Sync", 0, 1, 1, "bool", group="sound")
add("dmot", "Delay Motion", 0, 1, 0, "bool", group="sound")
choice("fxtype", "Effect Type", FXTYPES, group="sound")
add("edit1", "Effect Edit 1", 0, 127, 64, "int", group="sound")
add("edit2", "Effect Edit 2", 0, 127, 64, "int", group="sound")
add("fxmot", "Effect Motion", 0, 1, 0, "bool", group="sound")
add("acc", "Accent", 0, 127, 64, "int", group="sound")
add("acclen", "Accent Last Step", 1, 64, 16, "int", group="sound")
choice("rtype", "Roll Type", ROLLTYPES, group="sound")
add("slices", "Slices", 16, 64, 16, "int", group="sound")
add("sens", "Slice Sens", 0, 100, 50, "int", group="sound")
add("dial", "Dial", 0, 1, 0)
choice("mode", "Mode", MODES)
add("row", "Row", 1, 5, 1, "int")
for k, n in (("play", "Play"), ("rec", "Record"), ("stop", "Stop"), ("tap", "Tap / Rest"), ("roll", "Roll"), ("up", "Row Up"),
             ("down", "Row Down"), ("write", "Write"), ("patset", "Pattern Set"), ("keyb", "Keyboard"), ("shift", "Shift"), ("left", "Select Left"),
             ("right", "Select Right")):
    tap(k, n)
choice("metro", "Metronome", ["Off", "Recording", "On"])
choice("start", "Start", ["With MPC", "By Hand"])
add("protect", "Protect", 0, 1, 0, "bool")
add("follow", "Follow", 0, 1, 0, "bool")
choice("notes", "MIDI Notes", NOTES)
add("chan", "MIDI Channel", 0, 16, 0, "int")                               # 0 = all
add("velo", "Velocity", 0, 100, 70, unit="%")
choice("knobs", "Knobs", ["Follow Pads", "Stay"])
add("base", "First Pad", 0, 96, 36, "int")
add("view", "Bar", 1, 4, 1, "int")
add("bank", "Pattern Bank", 1, 4, 1, "int")
add("octave", "Keyboard Octave", -2, 2, 0, "int")
add("song", "Song", 0, 1, 0, "bool")
add("songpos", "Song Position", 1, 64, 1, "int")
add("sview", "Song Page", 1, 4, 1, "int")
choice("slane", "Song Lane", SLANES)
for n in range(1, 17):
    add("sf%d" % n, "Song Fader %d" % n, 0, 1, 0)
for n in range(1, 17):
    tap("sk%d" % n, "Song Key %d" % n)

# ---- the chosen part: the panel's knobs stand for it, whichever it is ----------------------------------------------------------
choice("part", "Part", ALL)
add("solo", "Solo", 0, 1, 0, "bool")
add("mutek", "Mute Keys", 0, 1, 0, "bool")
for pid, name, lo, hi, val in KNOBS:
    if lo is None:
        choice("e_" + pid, "Part " + name, OFFON, val)
    else:
        add("e_" + pid, "Part " + name, lo, hi, val, "int")
add("e_len", "Part Last Step", 1, 64, 16, "int")
add("e_mute", "Part Mute", 0, 1, 0, "bool")
choice("lane", "Lane", LANES)
for k, n in (("kw", "Sample Key"), ("km", "Motion Key"), ("kfx", "Effect Type Key"), ("prev", "Part Before"), ("next", "Part After")):
    tap(k, n)
for n in range(1, 17):
    tap("st%d" % n, "Step %d" % n)
for n in range(1, 17):
    add("f%d" % n, "Fader %d" % n, 0, 1, 0)
for n in range(1, 17):
    tap("pk%d" % n, "Part Key %d" % n)

# ---- the ten parts ----------------------------------------------------------------------------------------------------------
for pre, long, short, own in PARTS:
    for pid, name, lo, hi, val in KNOBS:
        if lo is None:
            choice(pre + "_" + pid, short + " " + name, OFFON, val, group="sound")
        else:
            add(pre + "_" + pid, short + " " + name, lo, hi, val, "int", group="sound")
    choice(pre + "_smp", short + " Sample", ["Slot %02d" % (i + 1) for i in range(SLOTS)], own["smp"] - 1, group="sound")
    choice(pre + "_mot", short + " Motion Seq", MOTION, group="sound")
    add(pre + "_len", short + " Last Step", 1, 64, 16, "int", group="sound")
    add(pre + "_roll", short + " Roll", 0, 1, 0, "bool", group="sound")
    add(pre + "_mute", short + " Mute", 0, 1, 0, "bool")
add("ac_mute", "Accent Mute", 0, 1, 0, "bool")
# the grid: a cell is on or off, and shows the bar that Select shows
SHORT = [q[2] for q in PARTS] + ["AC"]
for r, short in enumerate(SHORT):
    for n in range(1, 17):
        add("g%d_%d" % (r + 1, n), "%s Grid %d" % (short, n), 0, 1, 0, "bool")

# ---- the SAMPLE page's keys
for k, n in (("bup", "Browse Up"), ("bdown", "Browse Down"), ("bback", "Browse Back"), ("bload", "Load"), ("slotm", "Slot Before"), ("slotp", "Slot After"),
             ("sclear", "Clear Slot"), ("snorm", "Normalize"), ("sprev", "Preview"), ("resamp", "Resample")):
    add(k, n, 0, 1, 0, "bool", group="keys", auto=False)
for n in range(1, 8):
    add("bk%d" % n, "Browse Line Key %d" % n, 0, 1, 0, "bool", group="keys", auto=False)

# ---- lamps and read-outs: set by the engine, never by a hand ----------------------------------------------------------------
LAMP_FRAMES = 4                      # dark, lit, playing, soft (selected, or the playhead on an empty step)
SEG_CHARS = " 0123456789AbCdEFGHiJLnoPrStUuy-="
SEG_DOTS = "AbCdPSFG01"              # the ones that also come with a point: A.08, S.01, 1.5
SEG_FRAMES = len(SEG_CHARS) + len(SEG_DOTS)


def lamp(pid, name, hi):
    add(pid, name, 0, hi, 0, "int", group="live", auto=False)


for n in (1, 2, 3):
    lamp("d%d" % n, "Digit %d" % n, SEG_FRAMES - 1)
lamp("info", "Read-out", 999)
lamp("peak", "Peak", 1)
lamp("beat", "Beat", 1)
lamp("bars", "Bar Lamps", 24)        # (playing bar 0-4) * 5 + (shown bar 0-4)
lamp("wlamp", "Write Lamp", 1)
lamp("orig", "Original Value", 1)
lamp("wl", "Sample Name", 999)       # the small glass on the panel: the chosen part's sample, two lines
lamp("wl2", "Sample Name 2", 999)
lamp("fxn", "Effect Name", len(FXTYPES) - 1)
lamp("ml", "Motion Lamps", 2)
for n in range(1, 17):
    lamp("l%d" % n, "Lamp %d" % n, LAMP_FRAMES - 1)
for n in range(1, 17):
    lamp("pl%d" % n, "Part Lamp %d" % n, LAMP_FRAMES - 1)
for n in range(1, 17):
    lamp("sl%d" % n, "Song Lamp %d" % n, LAMP_FRAMES - 1)
for r, short in enumerate(SHORT):
    lamp("at%d" % (r + 1), short + " Playhead", 16)

# ---- the PADS page: "learn": 0 nothing, 1..10 waiting for a pad for that sound, 11 reset all. "pad..": only shows which note plays a sound.
PAD_SOUNDS = [q[1] for q in PARTS]
choice("learn", "Learn", ["Off"] + PAD_SOUNDS + ["Reset All"], group="pads", auto=False)
for _n, _name in enumerate(PAD_SOUNDS):
    add("pad%d" % _n, "Pad " + _name, 0, 128, 36 + _n, "int", group="pads", auto=False)

# ---- the SAMPLE page: keys that act once, and texts the plugin's file thread writes
for n in range(1, 8):
    lamp("bl%d" % n, "Browse Line %d" % n, 999)
lamp("bpath", "Browse Path", 999)
lamp("bstat", "File Status", 999)
lamp("sname", "Slot Name", 999)
lamp("sinfo", "Slot Info", 999)
lamp("smem", "Sample Memory", 999)
lamp("rlamp", "Resample Lamp", 1)

# 0.1.2: a file of the Banks folder on a knob, for hosts without a touch screen. 0 = none. Appended last: the order is permanent
# (the id "bank" is the pattern bank's)
add("sbank", "Sample Bank", 0, 99, 0, "int")

ID = {p["id"]: i for i, p in enumerate(params)}
SOUND = [i for i, p in enumerate(params) if p["group"] == "sound"]      # what a pattern keeps besides its steps
# (tab, function key, sub page)
TABS = [("PANEL", 0, 0), ("STEPS", 1, 0), ("GRID 1", 2, 0), ("GRID 2", 2, 1), ("SAMPLE", 3, 0), ("SONG", 4, 0), ("MIX", 5, 0), ("PADS", 5, 1)]
PANEL_COLS = [["volume", "dial", "row", "mode"], ["e_pitch", "e_filter", "e_level", "e_pan"], ["e_start", "e_end", "e_rev", "e_fx"],
              ["ddep", "dtime", "edit1", "edit2"]]
MIX_COLS = [["p1_level", "p2_level", "p3_level", "p4_level"], ["p5_level", "p6a_level", "p6b_level", "p7a_level"],
            ["p7b_level", "sl_level", "acc", "trans"], ["volume", "swing", "ddep", "dtime"]]
GRID_COLS = [["e_pitch", "e_filter"], ["e_level", "e_pan"], ["e_start", "e_end"], ["e_rev", "e_fx"]]
SAMPLE_COLS = [["e_start", "e_end", "e_pitch", "e_filter"], ["slices", "sens", "edit1", "edit2"]]
QLINKS = {"PANEL": PANEL_COLS, "MIX": MIX_COLS, "GRID 1": GRID_COLS, "GRID 2": GRID_COLS, "SAMPLE": SAMPLE_COLS}      # columns, top down
QROWS = {                             # rows of four faders, each read from the left
    "STEPS": [["f%d" % (4 * r + c) for c in range(1, 5)] for r in range(4)],
    "SONG": [["sf%d" % (4 * r + c) for c in range(1, 5)] for r in range(4)],
}
# the Part Select block, in the places of the MPC's pads: key 1 is bottom left
PART_KEYS = ["1", "2", "3", "4", "5", "6A", "6B", "7A", "7B", "Slice", "Accent", "Solo", "Reverse", "Effect", "Roll", "Mute"]


def generate():
    path = root / "plugin.json"
    p = json.loads(path.read_text(encoding="utf-8")) if path.exists() else {"format": "vst2"}
    p.update(name="Tribal Samplez", manufacturer="GreasyCratez", version=VERSION, author="GreasyCratez", kind="instrument", uid=UID, numInputs=0, numOutputs=2,
             category="Drum", license="MIT", url="https://greasy.wtf/cratez", description=DESCRIPTION)
    path.write_text(json.dumps(p, indent=2) + "\n", encoding="utf-8")
    assert len(ID) == len(params) and len({q["name"] for q in params}) == len(params)
    c = lambda s: json.dumps(s)
    src = ["// Written by tools/panel.py: do not edit. The order and the ids are permanent.", "#pragma once",
           '#include "mpc_plugin.h"', "namespace ts {", "enum Param {"]
    ids = ["p_" + q["id"] for q in params] + ["Count"]
    src += ["    " + ", ".join(ids[i:i + 12]) + "," for i in range(0, len(ids), 12)] + ["};"]
    src += ["constexpr int kSounds = %d, kParts = kSounds + 1, kAccent = kSounds, kSlots = %d;" % (len(PARTS), SLOTS),
            "constexpr int kKnobs = %d, kStepLanes = %d, kPart = p_p2_pitch - p_p1_pitch;     // a part's parameter = Part 1's twin + part * kPart" % (len(KNOBS), len(STEP_LANES)),
            "constexpr int kSoundCount = %d;" % len(SOUND), "constexpr int kSound[kSoundCount] = {" + ", ".join(map(str, SOUND)) + "};",
            "constexpr const char* kSegChars = %s;" % c(SEG_CHARS), "constexpr const char* kSegDots = %s;" % c(SEG_DOTS),
            "constexpr int kTimes = %d, kRolls = %d, kLanes = %d;" % (len(TIMES), len(ROLLS), len(LANES))]
    for nm, a in (("kTimeText", TIMES), ("kRollText", ROLLS), ("kLaneText", LANES), ("kKnobText", [k[1] for k in KNOBS]), ("kPartText", ALL)):
        src.append("constexpr const char* %s[] = {%s};" % (nm, ", ".join(c(t) for t in a)))
    src.append("constexpr const char* kUnit[] = {%s};" % ", ".join(c(q["unit"]) for q in params))
    src.append("inline void declare(mpc::Plugin& p)\n{")
    for q in params:
        k = q["kind"]
        if k == "choice":
            a = "{%s}, %d" % (", ".join(c(t) for t in q["choices"]), q["val"])
        elif k == "bool":
            a = "true" if q["val"] else "false"
        elif k == "int":
            a = "%d, %d, %d" % (q["lo"], q["hi"], q["val"])
        else:
            a = "%s, %s, %s, \"\", %d" % (float(q["lo"]), float(q["hi"]), float(q["val"]), q["dec"])
        call = 'mpc::%sParam("%s", "%s", %s)' % (k, q["id"], q["name"], a)
        src.append("    p.addParam(%s);" % call if q["auto"] else "    { auto q = %s; q.automatable = false; p.addParam(q); }" % call)
    src += ["}", "}  // namespace ts"]
    (root / "src").mkdir(exist_ok=True)
    (root / "src/ts_params.h").write_text("\n".join(src) + "\n", encoding="utf-8")
    print("panel: %d parameters (%d in a pattern, %d lamps), %d pages" %
          (len(params), len(SOUND), sum(q["group"] == "live" for q in params), len(TABS)))


if __name__ == "__main__":
    generate()
