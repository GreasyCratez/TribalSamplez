"""Tribal Samplez's own sounds, calculated here: python tools/make_content.py
writes Content/Samples/*.wav (44.1 kHz, 16 bit) and src/ts_sounds.h (which of them fill the slots of a new project).
Nothing is recorded or taken from a machine or a library.
"""
import wave
from pathlib import Path

import numpy as np

root = Path(__file__).resolve().parents[1]
OUT = root / "Content/Samples"
SR = 44100
rng = np.random.default_rng(1999)


def t(sec):
    return np.arange(int(round(sec * SR))) / SR


def env(sec, t60, attack=0.001):
    x = t(sec)
    return np.minimum(1, x / max(attack, 1e-5)) * np.exp(-6.91 * x / t60)


def noise(n):
    return rng.uniform(-1, 1, n)


def band(x, lo=None, hi=None, order=2):
    """A soft-sided band by FFT (the sounds are short, and this runs once)."""
    n = len(x)
    f = np.fft.rfftfreq(2 * n, 1 / SR)
    g = np.ones_like(f)
    if lo:
        g *= (f / lo) ** (2 * order) / (1 + (f / lo) ** (2 * order))
    if hi:
        g *= 1 / (1 + (f / hi) ** (2 * order))
    return np.fft.irfft(np.fft.rfft(x, 2 * n) * np.sqrt(g))[:n]


def glide(sec, a, b, k):
    """A sine falling (or rising) from a to b Hz with time constant k."""
    x = t(sec)
    f = b + (a - b) * np.exp(-x / k)
    return np.sin(2 * np.pi * np.cumsum(f) / SR)


def saw(f, sec, top=16000.0, phase=0.0):
    """A band-limited saw by adding its harmonics."""
    x = t(sec)
    y = np.zeros_like(x)
    for h in range(1, int(top / f) + 1):
        y += np.sin(2 * np.pi * h * (f * x + phase)) / h
    return y * 0.6


def kick(sec, a, b, k, t60, click=0.0, drive=1.0):
    y = glide(sec, a, b, k) * env(sec, t60)
    y = np.tanh(y * drive) / np.tanh(drive)
    return y + click * band(noise(len(y)), 1500, 7000) * env(sec, 0.012)


def snare(sec, f, tone, hiss, t60, lo=1500, hi=11000):
    y = tone * (glide(sec, f * 1.6, f, 0.012) + 0.5 * glide(sec, f * 2.4, f * 1.7, 0.01)) * env(sec, t60 * 0.5)
    return y + hiss * band(noise(len(y)), lo, hi) * env(sec, t60)


def clap(sec, t60, centre):
    n = len(t(sec))
    e = np.zeros(n)
    for i, at in enumerate((0.0, 0.011, 0.019, 0.030)):
        s = int(at * SR)
        m = n - s
        e[s:] = np.maximum(e[s:], np.exp(-np.arange(m) / SR / (0.004 if i < 3 else t60 / 6.91)))
    return band(noise(n), centre * 0.6, centre * 2.2) * e


def metal(sec, base, t60, lo, hiss=0.4):
    x = t(sec)
    y = sum(np.sign(np.sin(2 * np.pi * base * r * x + r)) for r in (1.0, 1.342, 1.723, 2.217, 2.708, 3.161)) / 6
    return band(y + hiss * noise(len(x)), lo, 17000, 3) * env(sec, t60)


def fm(sec, f, ratio, index, t60, k=0.3):
    x = t(sec)
    return np.sin(2 * np.pi * f * x + index * np.exp(-x / k) * np.sin(2 * np.pi * f * ratio * x)) * env(sec, t60)


def stereo(l, r=None, spread=0.012):
    if r is None:
        d = int(spread * SR)
        r = np.concatenate([np.zeros(d), l])[: len(l)]
        return np.stack([l + 0.25 * r, r + 0.25 * l], 1)
    return np.stack([l, r], 1)


def chord(freqs, sec, t60, top, detune=0.004):
    l = sum(saw(f * (1 - detune), sec, top, 0.1 * i) for i, f in enumerate(freqs))
    r = sum(saw(f * (1 + detune), sec, top, 0.37 * i) for i, f in enumerate(freqs))
    e = env(sec, t60, 0.004)
    return stereo(l * e, r * e)


def vowel(sec, f):
    y = saw(f, sec, 9000) * env(sec, sec * 1.4, 0.03)
    return band(y, 650, 800, 3) + 0.7 * band(y, 1050, 1250, 4) + 0.25 * band(y, 2500, 2900, 4)


SOUNDS = {}


def put(name, y, peak=0.89):
    y = np.asarray(y, float)
    y = y - y.mean(0)
    n = len(y)
    f = min(n, int(0.008 * SR))
    ramp = np.ones(n)
    ramp[n - f:] = np.linspace(1, 0, f)
    ramp[:8] = np.linspace(0, 1, 8)
    y = y * (ramp if y.ndim == 1 else ramp[:, None])
    SOUNDS[name] = y * (peak / np.max(np.abs(y)))


put("Kick Deep", kick(0.75, 130, 46, 0.035, 0.62, 0.12))
put("Kick Punch", kick(0.45, 210, 54, 0.022, 0.34, 0.25, 1.8))
put("Kick Hard", kick(0.5, 260, 50, 0.03, 0.4, 0.35, 4.5), 0.8)
put("Kick Soft", kick(0.4, 110, 58, 0.03, 0.28))
put("Snare Wide", snare(0.45, 185, 0.7, 0.9, 0.32))
put("Snare Snap", snare(0.3, 230, 0.6, 1.0, 0.18, 2500, 13000))
put("Snare Dry", snare(0.25, 200, 0.9, 0.55, 0.14, 900, 6000))
put("Rim Tick", (glide(0.12, 1900, 1650, 0.01) + 0.5 * glide(0.12, 600, 480, 0.01)) * env(0.12, 0.05), 0.75)
put("Clap Room", clap(0.55, 0.38, 1300), 0.82)
put("Clap Short", clap(0.3, 0.15, 1700), 0.82)
put("Hat Closed", metal(0.12, 320, 0.075, 7000), 0.6)
put("Hat Tight", metal(0.08, 410, 0.04, 8500), 0.6)
put("Hat Open", metal(0.65, 320, 0.55, 6500), 0.55)
put("Hat Soft", band(noise(int(0.14 * SR)), 6000, 12000) * env(0.14, 0.09, 0.004), 0.5)
put("Shaker", band(noise(int(0.16 * SR)), 4500, 11000) * env(0.16, 0.13, 0.03), 0.5)
put("Crash Mist", stereo(metal(1.8, 270, 1.6, 3500, 1.4), metal(1.8, 283, 1.6, 3500, 1.4)), 0.55)
put("Tom Low", kick(0.6, 150, 92, 0.06, 0.48, 0.06))
put("Tom High", kick(0.45, 240, 160, 0.05, 0.34, 0.06), 0.85)
put("Wood Tap", (fm(0.16, 820, 1.41, 1.6, 0.09, 0.02)), 0.7)
put("Conga Bop", kick(0.3, 420, 310, 0.015, 0.22, 0.1), 0.75)
put("Bass Round", band(saw(55, 0.8) + glide(0.8, 55, 55, 1), None, 420, 2) * env(0.8, 0.9, 0.003))
put("Stab Minor", chord((220.0, 261.63, 329.63), 0.55, 0.45, 7000), 0.7)
put("Loop Seed", np.zeros(300) + np.sin(np.arange(300)))     # replaced below
del SOUNDS["Loop Seed"]
put("Cow Pipe", (np.sign(np.sin(2 * np.pi * 545 * t(0.35))) * 0.5 + 0.5 * np.sign(np.sin(2 * np.pi * 815 * t(0.35)))) * env(0.35, 0.22), 0.6)
put("Glass Bell", fm(1.2, 1046.5, 3.51, 2.2, 1.0, 0.25), 0.6)
put("Vox Ah", vowel(0.6, 196.0), 0.75)
put("Organ Hit", sum(np.sin(2 * np.pi * 261.63 * h * t(0.45)) / (1 + 0.6 * i) for i, h in enumerate((0.5, 1, 1.5, 2, 3, 4))) * env(0.45, 0.9, 0.004), 0.7)
put("Zap Fall", glide(0.35, 3800, 70, 0.05) * env(0.35, 0.3), 0.7)
put("Blip Up", glide(0.18, 300, 1500, 0.05) * env(0.18, 0.2), 0.65)
put("Air Swell", band(noise(int(0.9 * SR)), 900, 7000) * (t(0.9) / 0.9) ** 3, 0.55)
put("Sweep Down", (band(noise(int(0.8 * SR)), 300, 1400, 3) * np.linspace(0, 1, int(0.8 * SR)) + band(noise(int(0.8 * SR)), 2500, 9000, 3) * np.linspace(1, 0, int(0.8 * SR))) * env(0.8, 0.9), 0.55)
put("Bass Growl", np.tanh(3 * band(saw(65.41, 0.6) + saw(65.9, 0.6), None, 900)) * env(0.6, 0.7, 0.003), 0.75)
put("Pluck", band(saw(220, 0.6), None, 3200, 1) * env(0.6, 0.3), 0.7)
put("Chord Wide", chord((174.61, 220.0, 261.63, 329.63), 1.4, 1.5, 6000, 0.006), 0.65)
put("Clang", fm(0.7, 311, 2.76, 5.0, 0.5, 0.2), 0.6)
put("Scratch Up", band(noise(int(0.25 * SR)) * 0.3 + saw(140, 0.25), 300, 3500) * np.sin(np.pi * t(0.25) / 0.25) * (0.6 + 0.4 * np.sin(2 * np.pi * 14 * t(0.25))), 0.6)
put("Sub Boom", kick(1.3, 90, 36, 0.08, 1.1), 0.85)


def loop(name, bpm, bars, lines, peak=0.85):
    """A loop of our own, built from the sounds above: (sound, sixteenth places, gain, pan)."""
    n = int(round(bars * 4 * 60 / bpm * SR))
    step = n / (16 * bars)
    y = np.zeros((n, 2))
    for sound, places, gain, pan in lines:
        x = SOUNDS[sound]
        x = x if x.ndim == 2 else np.stack([x, x], 1)
        for p in places:
            a = int(round(p * step))
            m = min(len(x), n - a)
            part = x[:m] * gain * np.array([min(1, 1 - pan), min(1, 1 + pan)])
            if m < len(x):
                part = part * np.linspace(1, 0, m)[:, None] ** 0.25
            y[a:a + m] += part
    f = int(0.004 * SR)
    y[-f:] *= np.linspace(1, 0, f)[:, None]
    SOUNDS["%s %dbpm" % (name, bpm)] = y * (peak / np.max(np.abs(y)))


loop("Loop Strut", 100, 1, [("Kick Punch", (0, 7, 10), 0.9, 0), ("Snare Dry", (4, 12), 0.7, 0), ("Hat Tight", (0, 2, 4, 6, 8, 10, 12, 14), 0.5, 0.2),
                            ("Conga Bop", (3, 9, 15), 0.45, -0.4), ("Rim Tick", (13,), 0.4, 0.4)])
loop("Loop Run", 125, 1, [("Kick Deep", (0, 4, 8, 12), 0.85, 0), ("Clap Short", (4, 12), 0.6, 0), ("Hat Open", (2, 6, 10, 14), 0.45, 0.25),
                          ("Shaker", (1, 3, 5, 7, 9, 11, 13, 15), 0.4, -0.3)])
loop("Loop Haze", 90, 2, [("Kick Soft", (0, 6, 10, 16, 19, 26), 0.9, 0), ("Snare Wide", (4, 12, 20, 28), 0.65, 0), ("Hat Soft", tuple(range(0, 32, 2)), 0.45, 0.2),
                          ("Stab Minor", (3, 18), 0.4, -0.2), ("Bass Round", (0, 11, 16, 24), 0.5, 0)])
loop("Loop Keys", 100, 1, [("Organ Hit", (0, 3, 6), 0.55, -0.25), ("Pluck", (8, 10, 11, 14), 0.6, 0.3), ("Bass Round", (0, 8), 0.6, 0)])

# the 24 slots a new project starts with; the eight others are free for the player and for resampling
PRELOAD = ["Kick Deep", "Kick Punch", "Kick Hard", "Kick Soft", "Snare Wide", "Snare Snap", "Snare Dry", "Rim Tick", "Clap Room", "Clap Short",
           "Hat Closed", "Hat Tight", "Hat Open", "Hat Soft", "Shaker", "Crash Mist", "Tom Low", "Tom High", "Wood Tap", "Conga Bop",
           "Bass Round", "Stab Minor", "Loop Strut 100bpm", "Loop Run 125bpm"]

if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    for old in OUT.glob("*.wav"):
        old.unlink()
    total = 0
    for name, y in SOUNDS.items():
        with wave.open(str(OUT / (name + ".wav")), "wb") as w:
            w.setnchannels(2 if y.ndim == 2 else 1)
            w.setsampwidth(2)
            w.setframerate(SR)
            w.writeframes((np.clip(y, -1, 1) * 32767).astype("<i2").tobytes())
        total += y.size * 2
    names = ", ".join('"%s"' % n for n in PRELOAD)
    (root / "src/ts_sounds.h").write_text("// Written by tools/make_content.py: do not edit.\n#pragma once\nnamespace ts {\nconstexpr int kPreloaded = %d;\n"
                                          "constexpr const char* kPreload[kPreloaded] = {%s};\n}  // namespace ts\n" % (len(PRELOAD), names), encoding="utf-8")
    assert all(n in SOUNDS for n in PRELOAD)
    print("content: %d sounds, %.1f MB" % (len(SOUNDS), total / 1e6))
