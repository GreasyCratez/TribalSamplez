// Effects.h - one rack of eleven insert effects, one at a time, two edits each. Nothing else of the plugin is needed: copy this file.
//
//   in (stereo) --> [ the chosen effect ] --> out (same buffers)
//
//   type          Edit 1                 Edit 2
//   Reverb        time                   level
//   Fla/Chorus    LFO rate               depth: chorus at the bottom, flanger at the top
//   Phaser        rate                   depth
//   Ring Mod      frequency              balance, dry to ring
//   Pitch Shft    pitch, 64 = as it is   dry level          (read through a band-limiting sinc)
//   Compressor    sensitivity, 0 = none  attack
//   Distortion    gain                   output level
//   Decimator     sample rate            bits               (up = dirtier)
//   Isolator      low - high balance     mid, 64 = as it is (mid has priority)
//   Res Filter    cutoff                 resonance
//   Wah           LFO rate               cutoff
//
// size() allocates (not in process()). run() is realtime safe. set() takes edits 0..1; a new type fades the old one out first.
// Our own designs: nothing is taken from another machine or library.
//
// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace gcfx {

enum Type { Reverb, Flanger, Phaser, Ring, PitchShift, Compressor, Distortion, Decimator, Isolator, ResFilter, Wah, kTypes };
constexpr float kPi = 3.14159265f;

inline float lim(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float soft(float x) { x = lim(x, -3.0f, 3.0f); const float q = x * x; return x * (27.0f + q) / (27.0f + 9.0f * q); }

// state-variable filter (topology preserving): low, band and high of one input
struct Svf
{
    float g = 0.1f, k = 1.4f, a1 = 0, a2 = 0, a3 = 0, z1 = 0, z2 = 0, low = 0, band = 0, high = 0;
    void set(float hz, float q, float fs)
    {
        g = std::tan(kPi * lim(hz / fs, 0.0002f, 0.45f)); k = 1.0f / std::max(0.3f, q);
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void run(float x)
    {
        const float v3 = x - z2, v1 = a1 * z1 + a2 * v3, v2 = z2 + a2 * z1 + a3 * v3;
        z1 = 2 * v1 - z1; z2 = 2 * v2 - z2; low = v2; band = v1; high = x - k * v1 - v2;
    }
    void clear() { z1 = z2 = low = band = high = 0; }
};

// Windowed-sinc reading of audio that is read faster than it was written: so many taps, 64 places between two samples,
// a kernel for every half semitone of speed up to two octaves and a little.
template <int kTaps> struct Sinc
{
    static constexpr int kPhases = 64, kClasses = 49;
    std::vector<float> t;
    static double i0(double x) { double s = 1, d = 1; for (int k = 1; k < 24; ++k) { d *= (x * x) / (4.0 * k * k); s += d; } return s; }
    void build()
    {
        if (!t.empty()) return;
        t.assign((size_t)kClasses * (kPhases + 1) * kTaps, 0.0f);
        const double beta = 6.5, norm = i0(beta);
        for (int c = 0; c < kClasses; ++c)
        {
            const double speed = std::pow(2.0, c / 24.0), fc = std::max(0.04, 0.5 / speed - 2.0 / kTaps);      // the stop band begins at the new Nyquist
            for (int p = 0; p <= kPhases; ++p)
            {
                float* row = &t[(size_t)(c * (kPhases + 1) + p) * kTaps];
                double sum = 0, v[kTaps];
                for (int i = 0; i < kTaps; ++i)
                {
                    const double x = i - (kTaps / 2 - 1) - (double)p / kPhases, u = x / (kTaps / 2);
                    const double w = std::fabs(u) >= 1 ? 0 : i0(beta * std::sqrt(1 - u * u)) / norm;
                    const double a = 2.0 * 3.14159265358979 * fc * x;
                    v[i] = 2 * fc * (std::fabs(a) < 1e-9 ? 1.0 : std::sin(a) / a) * w;
                    sum += v[i];
                }
                for (int i = 0; i < kTaps; ++i) row[i] = (float)(v[i] / sum);
            }
        }
    }
    // a plain array with room for kTaps / 2 samples on both sides of the place
    float readLine(const float* x, double pos, int cls) const
    {
        const int i = (int)std::floor(pos);
        const float f = (float)(pos - i) * kPhases;
        const int p = std::min((int)f, kPhases - 1);
        const float m = f - (float)p;
        const float* a = &t[(size_t)(cls * (kPhases + 1) + p) * kTaps];
        const float* c = a + kTaps;
        const float* from = x + i - (kTaps / 2 - 1);
        float s = 0;
        for (int k = 0; k < kTaps; ++k) s += from[k] * (a[k] + (c[k] - a[k]) * m);
        return s;
    }
    // the ring buffer b (size a power of two) at place pos (samples written, fractional), for a read speed of so many
    float read(const float* b, int mask, double pos, int cls) const
    {
        const int i = (int)std::floor(pos);
        const float f = (float)(pos - i) * kPhases;
        const int p = std::min((int)f, kPhases - 1);
        const float m = f - (float)p;
        const float* a = &t[(size_t)(cls * (kPhases + 1) + p) * kTaps];
        const float* c = a + kTaps;
        float s = 0;
        for (int k = 0; k < kTaps; ++k) s += b[(size_t)((i - (kTaps / 2 - 1) + k) & mask)] * (a[k] + (c[k] - a[k]) * m);
        return s;
    }
};

class Rack
{
public:
    void size(double rate)
    {
        fs_ = (float)rate;
        int n = 1024; while (n < fs_ * 0.11f) n *= 2;
        for (auto& v : line_) v.assign((size_t)n, 0.0f);
        mask_ = n - 1;
        for (int c = 0; c < 2; ++c)
        {
            static const float kAp[4] = {0.0047f, 0.0036f, 0.0127f, 0.0093f};
            static const float kCombs[6] = {0.0297f, 0.0371f, 0.0411f, 0.0437f, 0.0533f, 0.0617f};
            for (int i = 0; i < 4; ++i) { ap_[c][i].assign((size_t)(kAp[i] * fs_ * (c ? 1.063f : 1.0f)) + 1, 0.0f); apAt_[c][i] = 0; }
            for (int i = 0; i < 6; ++i) { comb_[c][i].assign((size_t)(kCombs[i] * fs_ * (c ? 1.041f : 1.0f)) + 1, 0.0f); combAt_[c][i] = 0; }
        }
        sinc_.build();
        reset();
    }
    void reset()
    {
        for (auto& v : line_) std::fill(v.begin(), v.end(), 0.0f);
        for (int c = 0; c < 2; ++c)
        {
            for (auto& v : ap_[c]) std::fill(v.begin(), v.end(), 0.0f);
            for (auto& v : comb_[c]) std::fill(v.begin(), v.end(), 0.0f);
            for (float& x : combLow_[c]) x = 0;
            for (float& x : ph_[c]) x = 0;
            a_[c].clear(); b_[c].clear(); fb_[c] = 0; held_[c] = 0;
        }
        w_ = 0; lfo_ = 0; car_ = 0; shift_ = 0; envl_ = 0; hold_ = 0; fade_ = 1; in_ = 0; fresh_ = true;
    }
    void set(int type, float edit1, float edit2)
    {
        want_ = type < 0 ? 0 : type >= kTypes ? kTypes - 1 : type;
        to1_ = lim(edit1, 0, 1); to2_ = lim(edit2, 0, 1);
    }
    int type() const { return type_; }

    void run(float* l, float* r, int n)
    {
        if (fresh_) { fresh_ = false; type_ = want_; e1_ = to1_; e2_ = to2_; }
        for (int at = 0; at < n; at += 32) stretch(l + at, r + at, std::min(32, n - at));
    }

private:
    void stretch(float* l, float* r, int n)
    {
        const float ease = 1.0f - std::exp(-(float)n / (0.02f * fs_));
        e1_ += (to1_ - e1_) * ease; e2_ += (to2_ - e2_) * ease;
        const float step = 1.0f / (0.006f * fs_);
        float gain[32];
        for (int i = 0; i < n; ++i) { fade_ = lim(fade_ + (want_ != type_ ? -step : step), 0, 1); gain[i] = fade_; }
        switch (type_)
        {
        case Reverb: reverb(l, r, n); break;
        case Flanger: flanger(l, r, n); break;
        case Phaser: phaser(l, r, n); break;
        case Ring: ring(l, r, n); break;
        case PitchShift: pitch(l, r, n); break;
        case Compressor: comp(l, r, n); break;
        case Distortion: dist(l, r, n); break;
        case Decimator: decim(l, r, n); break;
        case Isolator: isolator(l, r, n); break;
        case ResFilter: filter(l, r, n); break;
        default: wah(l, r, n); break;
        }
        for (int i = 0; i < n; ++i) { l[i] *= gain[i]; r[i] *= gain[i]; }
        if (want_ != type_ && fade_ <= 0) { const int t = want_; reset(); fresh_ = false; type_ = want_ = t; fade_ = 0; }
    }
    float spin(float hz, int n) { const float was = lfo_; lfo_ += hz * (float)n / fs_; lfo_ -= std::floor(lfo_); return was; }

    void reverb(float* l, float* r, int n)
    {
        const float rt = 0.25f * std::pow(28.0f, e1_), wet = 1.1f * e2_ * e2_;
        float g[2][6];
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 6; ++i) g[c][i] = std::pow(10.0f, -3.0f * (float)comb_[c][i].size() / (rt * fs_));
        for (int k = 0; k < n; ++k)
        {
            const float in = 0.5f * (l[k] + r[k]) + 1e-18f;
            for (int c = 0; c < 2; ++c)
            {
                float x = in;
                for (int i = 0; i < 2; ++i) x = allpass(c, i, x, 0.65f);
                float sum = 0;
                for (int i = 0; i < 6; ++i)
                {
                    std::vector<float>& d = comb_[c][i]; int& p = combAt_[c][i];
                    const float y = d[(size_t)p];
                    combLow_[c][i] += (y - combLow_[c][i]) * 0.55f;
                    d[(size_t)p] = x + combLow_[c][i] * g[c][i];
                    if (++p >= (int)d.size()) p = 0;
                    sum += (i & 1) ? -y : y;
                }
                for (int i = 2; i < 4; ++i) sum = allpass(c, i, sum, 0.55f);
                (c ? r[k] : l[k]) += sum * wet * 0.28f;
            }
        }
    }
    float allpass(int c, int i, float x, float g)
    {
        std::vector<float>& d = ap_[c][i]; int& p = apAt_[c][i];
        const float z = d[(size_t)p], y = z - g * x;
        d[(size_t)p] = x + g * y;
        if (++p >= (int)d.size()) p = 0;
        return y;
    }
    float tap(int c, float back) const
    {
        const int i = (int)back; const float f = back - (float)i;
        const float a = line_[c][(size_t)((w_ - i) & mask_)], b = line_[c][(size_t)((w_ - i - 1) & mask_)];
        return a + (b - a) * f;
    }
    void flanger(float* l, float* r, int n)
    {
        const float rate = 0.05f * std::pow(160.0f, e1_), d = e2_;
        const float base = (0.012f + (0.0004f - 0.012f) * d) * fs_, swing = (0.004f + 0.0022f * d) * fs_ * (0.25f + 0.75f * d), feed = 0.72f * d * d;
        const float ph = spin(rate, n), dph = rate / fs_;
        for (int k = 0; k < n; ++k)
        {
            for (int c = 0; c < 2; ++c)
            {
                float& s = c ? r[k] : l[k];
                const float m = 0.5f - 0.5f * std::cos(2 * kPi * (ph + dph * (float)k + (c ? 0.25f : 0.0f)));
                const float y = tap(c, 2.0f + base + swing * m);
                line_[c][(size_t)(w_ & mask_)] = s * in_ + soft(y * feed) + 1e-18f;
                s = 0.66f * (s + y);
            }
            in_ = std::min(1.0f, in_ + 200.0f / (fs_ * 1.0f)); ++w_;      // a cleared line takes its input in over 5 ms
        }
    }
    void phaser(float* l, float* r, int n)
    {
        const float rate = 0.04f * std::pow(200.0f, e1_), ph = spin(rate, n);
        float co[2];
        for (int c = 0; c < 2; ++c)
        {
            const float m = 0.5f - 0.5f * std::cos(2 * kPi * (ph + (c ? 0.25f : 0.0f))), hz = 180.0f * std::pow(2.0f, 5.0f * m * e2_ + 2.0f * (1 - e2_));
            const float t = std::tan(kPi * std::min(0.45f, hz / fs_));
            co[c] = (t - 1) / (t + 1);
        }
        for (int k = 0; k < n; ++k)
            for (int c = 0; c < 2; ++c)
            {
                float& s = c ? r[k] : l[k];
                float x = s + 0.55f * e2_ * fb_[c] + 1e-18f;
                for (int i = 0; i < 6; ++i) { const float y = co[c] * x + ph_[c][i]; ph_[c][i] = x - co[c] * y; x = y; }
                fb_[c] = soft(x);
                s = 0.62f * (s + x);
            }
    }
    void ring(float* l, float* r, int n)
    {
        const float hz = 20.0f * std::pow(250.0f, e1_), bal = e2_, inc = hz / fs_;
        for (int k = 0; k < n; ++k)
        {
            const float m = std::sin(2 * kPi * car_);
            car_ += inc; if (car_ >= 1) car_ -= 1;
            l[k] += (l[k] * m * 1.4f - l[k]) * bal; r[k] += (r[k] * m * 1.4f - r[k]) * bal;
        }
    }
    void pitch(float* l, float* r, int n)
    {
        const float semis = std::floor(lim((e1_ * 127.0f - 64.0f) / 63.0f, -1.0f, 1.0f) * 24.0f + 0.5f), ratio = std::pow(2.0f, semis / 12.0f), dry = e2_;
        const int cls = ratio <= 1 ? 0 : std::min(Sinc<64>::kClasses - 1, (int)std::ceil(semis * 2 - 0.01f));
        const float win = 0.04f * fs_, move = (1.0f - ratio) / win;      // the taps drift through the window
        for (int k = 0; k < n; ++k)
        {
            line_[0][(size_t)(w_ & mask_)] = l[k] * in_; line_[1][(size_t)(w_ & mask_)] = r[k] * in_;
            in_ = std::min(1.0f, in_ + 200.0f / fs_);
            float out[2] = {0, 0};
            for (int h = 0; h < 2; ++h)
            {
                float p = shift_ + 0.5f * (float)h; p -= std::floor(p);
                const float g = std::sin(kPi * p);
                const double pos = (double)(w_ & mask_) - (64 / 2 + 2) - p * win + (mask_ + 1);
                for (int c = 0; c < 2; ++c) out[c] += sinc_.read(line_[c].data(), mask_, pos, cls) * g * g;
            }
            l[k] = out[0] + dry * l[k]; r[k] = out[1] + dry * r[k];
            shift_ += move; shift_ -= std::floor(shift_);
            ++w_;
        }
    }
    void comp(float* l, float* r, int n)
    {
        const float sens = e1_, threshold = std::pow(10.0f, -34.0f * sens / 20.0f), slope = 0.85f * std::min(1.0f, sens * 4.0f);
        const float up = 1 - std::exp(-1 / ((0.0005f * std::pow(160.0f, e2_)) * fs_)), down = 1 - std::exp(-1 / (0.12f * fs_));
        const float make = std::pow(10.0f, 34.0f * sens * slope * 0.55f / 20.0f);
        for (int k = 0; k < n; ++k)
        {
            const float level = std::max(std::fabs(l[k]), std::fabs(r[k]));
            envl_ += (level - envl_) * (level > envl_ ? up : down) + 1e-20f;
            const float g = envl_ > threshold ? std::pow(envl_ / threshold, -slope) : 1.0f;
            l[k] *= g * make; r[k] *= g * make;
        }
    }
    void dist(float* l, float* r, int n)
    {
        const float gain = std::pow(90.0f, e1_), out = 1.1f * e2_ / (1.0f + 0.35f * e1_);
        a_[0].set(7000.0f, 0.7f, fs_); a_[1].set(7000.0f, 0.7f, fs_);
        for (int k = 0; k < n; ++k)
            for (int c = 0; c < 2; ++c)
            {
                float& s = c ? r[k] : l[k];
                const float mid = 0.5f * (held_[c] + s);                  // twice the rate, then down again
                const float y = 0.5f * (soft(mid * gain) + soft(s * gain));
                held_[c] = s;
                a_[c].run(y);
                s = a_[c].low * out;
            }
    }
    void decim(float* l, float* r, int n)
    {
        const float rate = 44100.0f * std::pow(1.0f / 44.0f, e1_), inc = std::min(1.0f, rate / fs_);
        const float steps = std::pow(2.0f, 15.0f - 12.0f * e2_);
        for (int k = 0; k < n; ++k)
        {
            hold_ += inc;
            if (hold_ >= 1) { hold_ -= 1; held_[0] = std::floor(l[k] * steps + 0.5f) / steps; held_[1] = std::floor(r[k] * steps + 0.5f) / steps; }
            l[k] = held_[0]; r[k] = held_[1];
        }
    }
    void isolator(float* l, float* r, int n)
    {
        for (int c = 0; c < 2; ++c) { a_[c].set(260.0f, 0.55f, fs_); b_[c].set(2600.0f, 0.55f, fs_); }
        const float bal = 2 * e1_ - 1.0079f, lowG = bal <= 0 ? 1.0f : std::max(0.0f, 1 - bal), highG = bal >= 0 ? 1.0f : std::max(0.0f, 1 + bal);
        const float m = e2_ * 127.0f / 64.0f, midG = m <= 1 ? m : 1 + (m - 1) * 1.0f;
        const float duck = m > 1 ? 1.0f - 0.6f * (m - 1) : 1.0f;          // the mid has priority: turned past the middle it pushes the ends back
        for (int k = 0; k < n; ++k)
            for (int c = 0; c < 2; ++c)
            {
                float& s = c ? r[k] : l[k];
                a_[c].run(s); b_[c].run(s);
                const float low = a_[c].low, high = b_[c].high, mid = s - low - high;
                s = (low * lowG + high * highG) * duck + mid * midG;
            }
    }
    void filter(float* l, float* r, int n)
    {
        const float hz = 60.0f * std::pow(250.0f, e1_), q = 0.7f * std::pow(16.0f, e2_), back = 1.0f / (1.0f + 0.7f * e2_);
        a_[0].set(hz, q, fs_); a_[1].set(hz, q, fs_);
        for (int k = 0; k < n; ++k)
            for (int c = 0; c < 2; ++c) { float& s = c ? r[k] : l[k]; a_[c].run(s + 1e-18f); s = soft(a_[c].low * back); }
    }
    void wah(float* l, float* r, int n)
    {
        const float rate = 0.1f * std::pow(80.0f, e1_), ph = spin(rate, n), m = std::sin(2 * kPi * ph);
        const float hz = 220.0f * std::pow(14.0f, e2_) * std::pow(2.0f, 1.2f * m);
        a_[0].set(hz, 4.5f, fs_); a_[1].set(hz, 4.5f, fs_);
        for (int k = 0; k < n; ++k)
            for (int c = 0; c < 2; ++c) { float& s = c ? r[k] : l[k]; a_[c].run(s + 1e-18f); s = soft(a_[c].band * 1.1f + s * 0.4f); }
    }

    float fs_ = 44100;
    std::vector<float> line_[2], ap_[2][4], comb_[2][6];
    int apAt_[2][4] = {}, combAt_[2][6] = {}, mask_ = 0, w_ = 0, type_ = 0, want_ = 0;
    float combLow_[2][6] = {}, ph_[2][6] = {}, fb_[2] = {}, held_[2] = {};
    float e1_ = 0.5f, e2_ = 0.5f, to1_ = 0.5f, to2_ = 0.5f, lfo_ = 0, car_ = 0, shift_ = 0, envl_ = 0, hold_ = 0, fade_ = 1, in_ = 0;
    bool fresh_ = true;
    Svf a_[2], b_[2];
    Sinc<64> sinc_;
};

}  // namespace gcfx
