"""Measures every factory pattern part by part (tests/probe --level) and writes the trims that balance them: tools/bank_levels.json.

    python tools/bank.py --no-level && python tools/level.py && python tools/bank.py

Each part is measured alone, by its loudest tenth of a second. Its goal depends on how bright it is: the kick leads, the hats sit
well under it, as ears hear them. What a pattern asks for itself ("level" in bank.py, 100 = nothing special) stays on top of
that. Then the whole pattern comes to one loudness.
"""
import json
import math
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import bank  # noqa: E402
import probe  # noqa: E402

GOALS = [(60, -11.5), (140, -12.5), (400, -17.5), (1200, -21.0), (3000, -23.5), (6000, -27.5), (12000, -30.0)]      # centre in Hz, dB RMS of 0.1 s
TOTAL, PEAK = -17.3, 0.95


def goal(hz):
    if hz <= GOALS[0][0]:
        return GOALS[0][1]
    for (a, x), (b, y) in zip(GOALS, GOALS[1:]):
        if hz <= b:
            return x + (y - x) * math.log(hz / a) / math.log(b / a)
    return GOALS[-1][1]


def measure():
    exe = probe.build()
    rows = [t.split("\t") for _, out in probe.spread(exe, [["--level", i, 8] for i in range(8)]) for t in out.splitlines() if t.count("\t") == 23]
    return {r[0]: [float(x) for x in r[1:]] for r in rows}


def main():
    path = pathlib.Path(__file__).parent / "bank_levels.json"
    trims = json.loads(path.read_text()) if path.exists() and "--again" in sys.argv else {}
    for name, m in measure().items():
        p = next(q for q in bank.PATTERNS if q["name"] == name)
        rms, pk, bal, rest = m[0], m[1], m[2], m[3:]
        levels, centres = rest[0::2], rest[1::2]
        have = trims.get(name, {})
        if "--again" in sys.argv:                        # second pass: only the whole
            whole = min(TOTAL - rms, 20 * math.log10(PEAK / pk))
            new = {k: v + whole for k, v in have.items()}
        else:
            new = {}
            for i, (lv, hz) in enumerate(zip(levels, centres)):
                if lv < -70:
                    continue                             # this part does not play here
                key = bank.PART[i] + "_level"
                wish = 40 * math.log10(p["sound"].get(key, 100) / 100)
                new[key] = goal(hz) + wish - lv
        trims[name] = {k: round(max(-30.0, min(14.0, v)), 1) for k, v in new.items()}
        print("%-20s %6.1f dB peak %.2f L/R %+.1f  %s" % (name, rms, pk, bal, " ".join("%s %+.0f" % (k.split("_")[0], v) for k, v in trims[name].items())))
    path.write_text(json.dumps(trims, indent=1, sort_keys=True) + "\n", encoding="utf-8")
    print("level: %d patterns" % len(trims))


if __name__ == "__main__":
    main()
