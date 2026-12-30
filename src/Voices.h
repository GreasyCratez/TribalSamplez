// Voices.h - the sound of Tribal Samplez.
//
//   ten parts, each: sample (varispeed, band-limited, forwards or back) --> low-pass --> level, pan --+--> dry ----------------+
//                                                                                                    +--> Effects.h (one) ----+--> delay
//   (6A and 6B cut each other, and so do 7A and 7B)                                                     (left feeds right, right feeds left)
//
// A part has one sounding voice and one that fades away, so a new hit never clicks. No allocation after size().
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 GreasyCratez
#pragma once
#include "Effects.h"
#include "Samples.h"
#include "ts_params.h"
#include <cstring>

namespace ts {

constexpr float kTau = 6.28318531f;
constexpr int kChunk = 16;
enum KnobIndex { Pitch, Filter, Level, Pan, Start, End, Rev, Fx };
enum PartIndex { P1, P2, P3, P4, P5, P6A, P6B, P7A, P7B, Slice };

inline float lim(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline bool stereoPart(int p) { return p == P1 || p == P3; }          // the two that keep a stereo sound's two sides

struct Rng
{
    uint32_t s = 0x9e3779b9u;
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }
};

// The Pitch knob, -64..63, in semitones: about three steps a semitone in the first octave and two in the second.
// 0 = 0, +6 = +1, +39 = +12, +63 = +24, -7 = -1, -40 = -12, -64 = -24.
inline float semisOf(float k)
{
    static const float at[] = {-64, -40, -7, 0, 6, 39, 63}, to[] = {-24, -12, -1, 0, 1, 12, 24};
    k = lim(k, -64.0f, 63.0f);
    int i = 0; while (i < 5 && k > at[i + 1]) ++i;
    return to[i] + (to[i + 1] - to[i]) * (k - at[i]) / (at[i + 1] - at[i]);
}

struct Tone { float semis = 0, filter = 1, level = 100 / 127.0f, pan = 0; bool fx = false; };      // a part, for the next few samples

struct Voice
{
    const Sample* s = nullptr;
    double pos = 0, from = 0, to = 0;                         // in samples of the file; plays from..to
    bool on = false, rev = false, inFade = false, fresh = true;
    float vel = 1, age = 0, kill = 1, killStep = 0, gl = 0, gr = 0, send = 0, offset = 0;
    gcfx::Svf f[2];
    void stop(float ms, float fs) { if (on) killStep = std::max(killStep, 1.0f / (ms * 0.001f * fs)); }
};

struct Echo                                                           // each side feeds the other
{
    std::vector<float> b[2]; int mask = 0, w = 0; long filled = 0; float now = 0, to = 0, fade = 1, damp[2] = {}, wet = 0, fb = 0;
    void size(double sr) { int n = 1024; while (n < sr * 4.2) n *= 2; for (auto& v : b) v.assign((size_t)n, 0.0f); mask = n - 1; clear(); }
    void clear() { damp[0] = damp[1] = 0; now = to; fade = 1; filled = 0; }      // nothing is wiped: what was written before is not read again
    float at(int c, float d) const
    {
        const int i = (int)d; const float f = d - (float)i;
        if (i + 1 > filled) return 0;
        const float p = b[c][(size_t)((w - i) & mask)], q = b[c][(size_t)((w - i - 1) & mask)];
        return p + (q - p) * f;
    }
    // delay in samples. glide: the time slides like tape; without it, it changes by a cross-fade
    void run(float* l, float* r, int n, float depth, float delay, bool glide, float fs)
    {
        const float ease = 1 - std::exp(-(float)n / (0.015f * fs)), one = 1.0f / (float)n, wet0 = wet, fb0 = fb;
        wet += ((depth < 0.004f ? 0 : 0.9f * std::pow(depth, 1.3f)) - wet) * ease; fb += (0.85f * depth - fb) * ease;
        if (wet < 1e-5f && depth < 0.004f) wet = 0;
        while (delay > (float)(mask - 8)) delay *= 0.5f;                // slow tempos: the same place, half the time
        const float want = std::max(32.0f, delay);
        if (now < 1) now = to = want;
        const float step = 1.0f / (0.03f * fs), lp = 1 - std::exp(-kTau * 6800.0f / fs), pull = 1 - std::exp(-1 / (0.045f * fs));
        for (int i = 0; i < n; ++i)
        {
            if (glide) { if (fade < 1) { now = to; fade = 1; } now += (want - now) * pull; to = now; }
            else if (fade >= 1) { now = to; if (std::fabs(want - to) > 0.5f) { to = want; fade = 0; } }
            const float k = (float)(i + 1) * one, wv = wet0 + (wet - wet0) * k, f = fb0 + (fb - fb0) * k;
            float a = at(0, now), c = at(1, now);
            if (fade < 1) { a += (at(0, to) - a) * fade; c += (at(1, to) - c) * fade; fade += step; }
            damp[0] += (a - damp[0]) * lp; damp[1] += (c - damp[1]) * lp;
            b[0][(size_t)w] = l[i] + gcfx::soft(f * damp[1]) + 1e-18f;
            b[1][(size_t)w] = r[i] + gcfx::soft(f * damp[0]) + 1e-18f;
            w = (w + 1) & mask; if (filled < mask) ++filled;
            l[i] += wv * a; r[i] += wv * c;
        }
    }
};

struct Mix { int fxType = 0; float e1 = 0.5f, e2 = 0.5f, depth = 0, delay = 10000; bool glide = false; };

struct Kit
{
    Voice v[kSounds][2]; gcfx::Rack rack; gcfx::Sinc<32> sinc; Echo echo; double sr = 44100; float panic = 1; bool stopping = false;

    void size(double rate) { sr = rate; sinc.build(); rack.size(rate); echo.size(rate); hush(); }
    void hush() { for (auto& p : v) for (Voice& x : p) { x.on = false; x.s = nullptr; } rack.reset(); echo.clear(); panic = 1; stopping = false; }
    // everything ends: a few milliseconds of fade, then the effect and the delay forget what they hold
    void stopAll() { for (auto& p : v) for (Voice& x : p) x.stop(5, (float)sr); stopping = true; }
    void choke(int part) { for (Voice& x : v[part]) x.stop(3, (float)sr); }

    // a new hit: from..to in samples of the file, semitones on top of the knob
    void strike(int part, const Sample* s, double from, double to, bool rev, float vel, float offset, bool piece)
    {
        if (stopping) hush();
        v[part][1] = v[part][0]; v[part][1].stop(3, (float)sr);
        Voice& x = v[part][0];
        x = Voice();
        if (!s) return;
        x.s = s; x.on = true; x.rev = rev; x.vel = vel; x.offset = offset;
        x.from = lim((float)from, 0.0f, (float)std::max(0, s->frames - 2));
        x.to = std::max(x.from + 2, std::min((double)s->frames, to));
        x.pos = rev ? x.to - 1 : x.from;
        x.inFade = rev || piece || x.from > 0;
    }
    bool uses(const Sample* s) const { for (auto& p : v) for (const Voice& x : p) if (x.on && x.s == s) return true; return false; }
    void drop(const Sample* s) { for (auto& p : v) for (Voice& x : p) if (x.s == s) x.stop(4, (float)sr); }

    // n <= kChunk samples
    void run(float* l, float* r, int n, const Tone* t, const Mix& m)
    {
        float bl[kChunk] = {}, br[kChunk] = {};
        for (int i = 0; i < n; ++i) l[i] = r[i] = 0;
        const float fs = (float)sr, ease = 1 - std::exp(-(float)n / (0.004f * fs));
        for (int p = 0; p < kSounds; ++p)
            for (int k = 0; k < 2; ++k)
                if (v[p][k].on) voice(v[p][k], p, t[p], l, r, bl, br, n, ease, fs);
        rack.set(m.fxType, m.e1, m.e2);
        rack.run(bl, br, n);
        for (int i = 0; i < n; ++i) { l[i] += bl[i]; r[i] += br[i]; }
        echo.run(l, r, n, m.depth, m.delay, m.glide, fs);
        if (stopping)
        {
            const float step = 1.0f / (0.012f * fs);
            for (int i = 0; i < n; ++i) { panic = std::max(0.0f, panic - step); l[i] *= panic; r[i] *= panic; }
            if (panic <= 0) hush();
        }
    }

private:
    void voice(Voice& x, int part, const Tone& t, float* l, float* r, float* bl, float* br, int n, float ease, float fs)
    {
        const Sample& s = *x.s;
        const float semis = t.semis + x.offset;
        double step = (double)s.rate / sr * std::pow(2.0, semis / 12.0);
        step = std::min(8.0, std::max(0.01, step));
        const int level = step > 4.0 ? 2 : step > 2.0 ? 1 : 0;
        const double rel = step / (1 << level), down = 1.0 / (1 << level);
        const bool exact = std::fabs(rel - 1.0) < 1e-7;
        const int cls = rel <= 1 ? 0 : std::min(48, (int)std::ceil(std::log2(rel) * 24 - 0.01));
        const int chans = stereoPart(part) && s.channels == 2 ? 2 : s.channels;
        const bool stereo = stereoPart(part) && s.channels == 2;
        const float* data[2] = {s.at(0, level), s.at(1, level)};
        const float g = t.level * (127.0f / 100.0f), gain = g * g * x.vel, pan = t.pan;
        const float tl = gain * (pan > 0 ? std::sqrt(1 - pan) : 1.0f), tr = gain * (pan < 0 ? std::sqrt(1 + pan) : 1.0f), ts = t.fx ? 1.0f : 0.0f;
        if (x.fresh) { x.fresh = false; x.gl = tl; x.gr = tr; x.send = ts; }
        const float gl0 = x.gl, gr0 = x.gr, s0 = x.send;
        x.gl += (tl - x.gl) * ease; x.gr += (tr - x.gr) * ease; x.send += (ts - x.send) * ease;
        if (std::fabs(x.send - ts) < 0.001f) x.send = ts;
        const bool filtered = t.filter < 0.995f;
        if (filtered) { const float hz = 40.0f * std::pow(2.0f, 9.0f * t.filter); x.f[0].set(hz, 0.75f, fs); x.f[1].set(hz, 0.75f, fs); }
        const float inLen = 0.001f * s.rate, outLen = 0.002f * s.rate, one = 1.0f / (float)n;
        for (int i = 0; i < n && x.on; ++i)
        {
            float y[2] = {0, 0};
            const double q = x.pos * down;
            const int at = (int)q;
            for (int c = 0; c < chans; ++c)
                y[c] = exact && q == (double)at ? data[c][at] : sinc.readLine(data[c], q, cls);
            if (!stereo) y[0] = y[1] = chans == 2 ? 0.5f * (y[0] + y[1]) : y[0];
            const double left = x.rev ? x.pos - x.from + 1 : x.to - x.pos, gone = x.rev ? x.to - 1 - x.pos : x.pos - x.from;
            float e = 1;
            if (x.inFade && gone < inLen) e = (float)(gone / inLen);
            if (left < outLen) e *= (float)std::max(0.0, left / outLen);
            if (x.killStep > 0) { x.kill -= x.killStep; if (x.kill <= 0) { x.on = false; x.kill = 0; } e *= x.kill; }
            const float k = (float)(i + 1) * one, send = s0 + (x.send - s0) * k;
            for (int c = 0; c < 2; ++c)
            {
                float z = y[c] * e;
                if (filtered) { x.f[c].run(z + 1e-18f); z = x.f[c].low; }
                z *= c ? gr0 + (x.gr - gr0) * k : gl0 + (x.gl - gl0) * k;
                (c ? r : l)[i] += z * (1 - send);
                (c ? br : bl)[i] += z * send;
            }
            x.pos += x.rev ? -step : step;
            if (x.rev ? x.pos < x.from : x.pos >= x.to) x.on = false;
        }
    }
};

}  // namespace ts
