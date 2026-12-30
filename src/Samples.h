// Samples.h - one loaded sound and what is measured from it once, on the file thread, never in process():
// two half-rate copies (so a sound played far above its pitch does not alias) and the places where new hits begin (for slicing).
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 GreasyCratez
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ts {

constexpr float kMaxSeconds = 30.0f;                       // of one file
constexpr size_t kMemoryCap = 4800000;                     // samples of all slots together, a stereo one counts twice: 109 s mono at 44.1 kHz
constexpr int kPad = 48, kMips = 3, kOnsets = 64;

struct Audio
{
    std::vector<float> L, R;                               // R empty: mono
    float rate = 44100;
    std::string path, name;
    double fileSeconds = 0;
};

struct Sample
{
    std::vector<float> ch[2][kMips];                       // channel, level (1, 1/2, 1/4 of the rate); each with kPad silent samples at both ends
    int frames = 0, channels = 1;
    float rate = 44100;
    int onset[kOnsets] = {}, onsets = 0;                   // strongest first
    std::string name, path;
    double fileSeconds = 0;
    const float* at(int c, int level) const { return ch[c < channels ? c : 0][level].data() + kPad; }
    int length(int level) const { return (int)ch[0][level].size() - 2 * kPad; }
    size_t cost() const { return (size_t)frames * (size_t)channels; }
};

// a 63-tap half-band low-pass, then every other sample
inline std::vector<float> halved(const float* x, int n)
{
    constexpr int kHalf = 31;
    float h[kHalf + 1];
    for (int i = 0; i <= kHalf; ++i)
    {
        const double a = 3.14159265358979 * i / 2.0, u = (double)i / (kHalf + 1);
        const double w = 0.42 + 0.5 * std::cos(3.14159265358979 * u) + 0.08 * std::cos(6.28318530717959 * u);
        h[i] = (float)(0.5 * (i == 0 ? 1.0 : std::sin(a) / a) * w);
    }
    std::vector<float> out((size_t)((n + 1) / 2) + 2 * kPad, 0.0f);
    for (int k = 0; k < (n + 1) / 2; ++k)
    {
        const int c = 2 * k;
        float s = h[0] * x[c];
        for (int i = 1; i <= kHalf; i += 2) s += h[i] * ((c - i >= 0 ? x[c - i] : 0.0f) + (c + i < n ? x[c + i] : 0.0f));
        out[(size_t)(kPad + k)] = s;
    }
    return out;
}

// Where the hits begin: rises of a short-window energy, cut at the quietest sample just before each
inline void findOnsets(Sample& s)
{
    const float* x = s.at(0, 0);
    const int hop = std::max(32, (int)(s.rate / 200.0f)), count = s.frames / hop;
    if (count < 4) return;
    std::vector<float> e((size_t)count);
    float top = 1e-9f;
    for (int k = 0; k < count; ++k)
    {
        float sum = 0;
        for (int i = k * hop; i < (k + 1) * hop; ++i) sum += x[i] * x[i];
        e[(size_t)k] = std::sqrt(sum / (float)hop);
        top = std::max(top, e[(size_t)k]);
    }
    struct Hit { float strength; int pos; };
    std::vector<Hit> found;
    const float quiet = top * 0.02f;
    int last = -(1 << 28);
    for (int k = 1; k < count; ++k)
    {
        const float before = std::max(e[(size_t)k - 1], k > 1 ? e[(size_t)k - 2] : 0.0f);
        if (e[(size_t)k] < quiet) continue;
        const float rise = std::log((e[(size_t)k] + quiet) / (before + quiet));
        if (rise < 0.35f || k * hop - last < (int)(0.04f * s.rate)) continue;
        float loud = 0;                                         // where in the two windows the hit really starts
        const int from = (k - 1) * hop, to = std::min(s.frames, (k + 1) * hop);
        for (int i = from; i < to; ++i) loud = std::max(loud, std::fabs(x[i]));
        int at = from;
        while (at < to - 1 && std::fabs(x[at]) < 0.1f * loud) ++at;
        int best = at;
        for (int i = at; i >= std::max(0, at - (int)(0.002f * s.rate)); --i) if (std::fabs(x[i]) < std::fabs(x[best])) best = i;
        last = k * hop;
        found.push_back({rise * std::sqrt(e[(size_t)std::min(count - 1, k + 1)]), best});
    }
    std::sort(found.begin(), found.end(), [](const Hit& a, const Hit& b) { return a.strength > b.strength || (a.strength == b.strength && a.pos < b.pos); });
    s.onsets = (int)std::min<size_t>(kOnsets, found.size());
    for (int k = 0; k < s.onsets; ++k) s.onset[k] = found[(size_t)k].pos;
}

// Where piece k of n begins, in the stretch from..to: the even grid, pulled to a hit near it. sens 0..100: how many of the hits count.
inline double sliceAt(const Sample& s, double from, double to, int n, int sens, int k)
{
    if (k <= 0) return from;
    if (k >= n) return to;
    const double piece = (to - from) / n, even = from + piece * k;
    const int use = (s.onsets * sens + 50) / 100;
    double best = even, reach = 0.45 * piece;
    for (int i = 0; i < use; ++i) { const double d = std::fabs((double)s.onset[i] - even); if (d < reach) { reach = d; best = s.onset[i]; } }
    return best;
}

// normalise: bring the loudest sample to 0.9
inline Sample* makeSample(Audio&& a, bool normalise)
{
    Sample* s = new Sample();
    s->frames = (int)a.L.size();
    s->channels = a.R.empty() ? 1 : 2;
    s->rate = a.rate;
    s->name = a.name;
    s->path = a.path;
    s->fileSeconds = a.fileSeconds;
    float peak = 1e-9f;
    for (float v : a.L) peak = std::max(peak, std::fabs(v));
    for (float v : a.R) peak = std::max(peak, std::fabs(v));
    const float g = normalise ? std::min(32.0f, 0.9f / peak) : 1.0f;
    for (int c = 0; c < s->channels; ++c)
    {
        std::vector<float>& from = c ? a.R : a.L;
        std::vector<float>& d = s->ch[c][0];
        d.assign((size_t)s->frames + 2 * kPad, 0.0f);
        for (int i = 0; i < s->frames; ++i) d[(size_t)(kPad + i)] = from[(size_t)i] * g;
        std::vector<float>().swap(from);
        for (int m = 1; m < kMips; ++m) s->ch[c][m] = halved(s->at(c, m - 1), (int)s->ch[c][m - 1].size() - 2 * kPad);
    }
    findOnsets(*s);
    return s;
}

}  // namespace ts
