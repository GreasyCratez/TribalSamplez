// Bank.h - 64 patterns (A.01 to d.16). A pattern is its sound (every knob of all parts and the effects), 64 steps for each of the eleven tracks, a
// motion lane for each of a part's eight knobs, two for the delay and two for the effect. Each pattern is kept twice: as it is now, and as it was last
// written with WRITE (at first: as it left the factory), so an edit is never lost with the project and can still be taken back.
//
// Everything is a relaxed atomic: the audio thread edits, the host's thread saves and loads.
//
// SPDX-License-Identifier: MIT
#pragma once
#include "ts_params.h"
#include "ts_factory.h"
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

namespace ts {

constexpr int kSteps = 64, kPatterns = 64, kSong = 64, kTune = 24;
constexpr int kMoves = kSounds * kKnobs + 4, kDelayMoves = kSounds * kKnobs, kFxMoves = kDelayMoves + 2;   // motion lanes: part * kKnobs + knob, Delay Depth and Time, Effect Edit 1 and 2

// One step in 24 bits: on 1 | level 7 | pitch 6 (24 = as it is) | roll 3 | chance 4 (tenths)
struct Step
{
    bool on = false; int level = 100, pitch = 0, roll = 0, chance = 10;
    Step() {}
    explicit Step(uint32_t v) : on((v & 1) != 0), level((v >> 1) & 127), pitch((int)((v >> 8) & 63) - kTune), roll((v >> 14) & 7), chance((v >> 17) & 15)
    { if (level < 1) level = 1; if (pitch > kTune) pitch = kTune; if (roll >= kRolls) roll = 0; if (chance < 1 || chance > 10) chance = 10; }
    uint32_t pack() const { return (uint32_t)on | (uint32_t)level << 1 | (uint32_t)(pitch + kTune) << 8 | (uint32_t)roll << 14 | (uint32_t)chance << 17; }
};
inline uint32_t blankStep() { return Step().pack(); }

struct Pattern
{
    std::atomic<float> sound[kSoundCount];                 // 0..1, in the order of kSound
    std::atomic<uint32_t> step[kParts][kSteps];
    std::atomic<uint8_t> move[kMoves][kSteps];             // 0 = no motion on this step, else 1 + (0..127)
    Step get(int p, int i) const { return Step(step[p][i].load(std::memory_order_relaxed)); }
    void put(int p, int i, const Step& s) { step[p][i].store(s.pack(), std::memory_order_relaxed); }
    int motion(int lane, int i) const { return move[lane][i].load(std::memory_order_relaxed); }
    void setMotion(int lane, int i, int v) { move[lane][i].store((uint8_t)v, std::memory_order_relaxed); }
    void copyPart(int to, const Pattern& f, int from)
    {
        for (int i = 0; i < kSteps; ++i) step[to][i].store(f.step[from][i].load(std::memory_order_relaxed), std::memory_order_relaxed);
        if (to < kSounds && from < kSounds)
            for (int k = 0; k < kKnobs; ++k) for (int i = 0; i < kSteps; ++i) setMotion(to * kKnobs + k, i, f.motion(from * kKnobs + k, i));
    }
    void copy(const Pattern& f)
    {
        for (int i = 0; i < kSoundCount; ++i) sound[i].store(f.sound[i].load(std::memory_order_relaxed), std::memory_order_relaxed);
        for (int p = 0; p < kParts; ++p) for (int i = 0; i < kSteps; ++i) step[p][i].store(f.step[p][i].load(std::memory_order_relaxed), std::memory_order_relaxed);
        for (int k = 0; k < kMoves; ++k) for (int i = 0; i < kSteps; ++i) setMotion(k, i, f.motion(k, i));
    }
    bool same(const Pattern& f) const
    {
        for (int i = 0; i < kSoundCount; ++i) if (std::fabs(sound[i].load(std::memory_order_relaxed) - f.sound[i].load(std::memory_order_relaxed)) > 1e-6f) return false;
        for (int p = 0; p < kParts; ++p) for (int i = 0; i < kSteps; ++i) if (step[p][i].load(std::memory_order_relaxed) != f.step[p][i].load(std::memory_order_relaxed)) return false;
        for (int k = 0; k < kMoves; ++k) for (int i = 0; i < kSteps; ++i) if (motion(k, i) != f.motion(k, i)) return false;
        return true;
    }
};

struct Slot { std::atomic<uint8_t> pattern, repeats; std::atomic<int8_t> ofs; };      // pattern 0 = the song ends here

struct Bank
{
    std::unique_ptr<Pattern[]> now{new Pattern[kPatterns]}, written{new Pattern[kPatterns]};
    Slot song[kSong];

    // The factory's pattern i. plug: only for the parameters' ranges and defaults
    static void factory(const mpc::Plugin& plug, int i, Pattern& d)
    {
        for (int s = 0; s < kSoundCount; ++s) { const mpc::Param& q = plug.param(kSound[s]); d.sound[s].store(q.toNormalised(q.def), std::memory_order_relaxed); }
        for (int p = 0; p < kParts; ++p) for (int n = 0; n < kSteps; ++n) d.put(p, n, Step());
        for (int k = 0; k < kMoves; ++k) for (int n = 0; n < kSteps; ++n) d.setMotion(k, n, 0);
        if (i >= kFactoryCount) return;
        const Factory& f = kFactory[i];
        for (int n = 0; n < f.sets; ++n) d.sound[f.set[n].sound].store(plug.param(kSound[f.set[n].sound]).toNormalised(f.set[n].value), std::memory_order_relaxed);
        for (int n = 0; n < f.steps; ++n) d.step[f.step[n].part][f.step[n].at].store(f.step[n].bits, std::memory_order_relaxed);
        for (int n = 0; n < f.moves; ++n) for (int s = 0; s < kSteps; ++s) d.setMotion(f.move[n].lane, s, f.move[n].v[s]);
    }
    void init(const mpc::Plugin& plug)
    {
        for (int i = 0; i < kPatterns; ++i) { factory(plug, i, now[i]); written[i].copy(now[i]); }
        blankSong();
    }
    void blankSong() { for (int i = 0; i < kSong; ++i) { song[i].pattern = (uint8_t)(i < 4 ? i + 1 : 0); song[i].repeats = 2; song[i].ofs = 0; } }

    // ---- saving: only what differs from the factory ----
    // u8 version | song 64 x 3 | then per kept pattern: u8 1 + index (+128 = the written copy), body | u8 0
    // body: the sound, 4 bytes each | per part: u8 count of steps that are not blank, each u8 place + 3 bytes | lanes in use: u8 1 + lane, 64 bytes | u8 0
    static void put32(std::vector<uint8_t>& o, uint32_t v) { for (int i = 0; i < 4; ++i) o.push_back((uint8_t)(v >> (8 * i))); }
    void save(const mpc::Plugin& plug, std::vector<uint8_t>& o) const
    {
        o.push_back(1);
        for (const Slot& s : song) { o.push_back(s.pattern.load()); o.push_back(s.repeats.load()); o.push_back((uint8_t)s.ofs.load()); }
        std::unique_ptr<Pattern> f(new Pattern);
        for (int i = 0; i < kPatterns; ++i)
        {
            factory(plug, i, *f);
            for (int w = 0; w < 2; ++w)
            {
                const Pattern& a = w ? written[i] : now[i];
                if (a.same(*f)) continue;
                o.push_back((uint8_t)(1 + i + 128 * w));
                for (const auto& v : a.sound) { const float x = v.load(); uint32_t u; std::memcpy(&u, &x, 4); put32(o, u); }
                for (int p = 0; p < kParts; ++p)
                {
                    const size_t head = o.size(); o.push_back(0);
                    for (int n = 0; n < kSteps; ++n)
                    {
                        const uint32_t u = a.step[p][n].load();
                        if (u == blankStep()) continue;
                        ++o[head]; o.push_back((uint8_t)n); for (int b = 0; b < 3; ++b) o.push_back((uint8_t)(u >> (8 * b)));
                    }
                }
                for (int k = 0; k < kMoves; ++k)
                {
                    bool any = false; for (int n = 0; n < kSteps; ++n) any = any || a.motion(k, n) != 0;
                    if (!any) continue;
                    o.push_back((uint8_t)(1 + k)); for (int n = 0; n < kSteps; ++n) o.push_back((uint8_t)a.motion(k, n));
                }
                o.push_back(0);
            }
        }
        o.push_back(0);
    }
    void load(const mpc::Plugin& plug, const uint8_t* d, size_t n)
    {
        if (n < 1 + 3 * kSong || d[0] != 1) return;
        init(plug);
        size_t at = 1;
        for (Slot& s : song)
        {
            s.pattern = (uint8_t)std::min<int>(d[at], kPatterns); s.repeats = (uint8_t)std::max(1, std::min<int>(d[at + 1], 16));
            s.ofs = (int8_t)std::max(-24, std::min<int>((int8_t)d[at + 2], 24)); at += 3;
        }
        while (at < n && d[at] != 0)
        {
            const int id = (d[at] & 127) - 1; const bool w = (d[at] & 128) != 0; ++at;
            if (id < 0 || id >= kPatterns || at + 4 * kSoundCount > n) return;
            Pattern& a = w ? written[id] : now[id];
            for (auto& v : a.sound)
            {
                uint32_t u = 0; for (int i = 0; i < 4; ++i) u |= (uint32_t)d[at + (size_t)i] << (8 * i);
                float x; std::memcpy(&x, &u, 4); at += 4;
                v.store(x >= 0 && x <= 1 ? x : 0.0f);
            }
            for (int p = 0; p < kParts; ++p)
            {
                for (int i = 0; i < kSteps; ++i) a.put(p, i, Step());
                if (at >= n) return;
                for (int c = d[at++]; c > 0; --c)
                {
                    if (at + 4 > n) return;
                    if (d[at] < kSteps) a.put(p, d[at], Step((uint32_t)d[at + 1] | (uint32_t)d[at + 2] << 8 | (uint32_t)d[at + 3] << 16));
                    at += 4;
                }
            }
            for (int k = 0; k < kMoves; ++k) for (int i = 0; i < kSteps; ++i) a.setMotion(k, i, 0);
            while (at < n && d[at] != 0)
            {
                const int k = d[at++] - 1;
                if (k >= kMoves || at + kSteps > n) return;
                for (int i = 0; i < kSteps; ++i) a.setMotion(k, i, std::min<int>(d[at++], 128));
            }
            if (at++ >= n) return;
        }
    }
};

}  // namespace ts
