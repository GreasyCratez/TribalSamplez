// Sound and behaviour checks for GreasyCratez Tribal Samplez. It runs the real plugin class, not a copy of its loop.
//
//   probe                 all checks (PASS / FAIL lines, exit code = failures);  --part N = only that part
//   probe --level I N     measures every Nth pattern from I (tools/level.py turns that into trims)
//   probe --wav DIR I N   renders the factory patterns, two rounds each
#include "mpc_plugin.h"
#include "../src/gc_preset_report.h"
#undef GC_PLUGIN_ENTRY
#define GC_PLUGIN_ENTRY(x)
#include "../src/Bank.h"
#include "../src/Voices.h"
#define private public                 // the checks look at the clock, the slots and the lamps too
#include "../src/Slots.h"
#include <algorithm>
#include <chrono>
#include <complex>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include "../src/TribalSamplez.cpp"
#undef private

using mpc::MidiEvent;
using mpc::MidiEvent;
typedef std::vector<float> Buf;
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

struct Rig
{
    struct Open : TribalSamplez { using mpc::Plugin::stateLoadPending_; };
    std::unique_ptr<Open> p{new Open()};
    int block = 128; bool run_files = true; double sr = 44100, bpm = 120, ppq = 0; bool playing = false; std::function<int()> sizes;
    std::vector<MidiEvent> q; Buf L, R;
    Rig() { p->slots_.folder("."); p->internalSetSampleRate(sr); p->internalSetBlockSize(512); p->internalResume(); files(); }
    void files() { p->slots_.round(); float a[64], b[64]; float* o[2] = {a, b}; mpc::ProcessContext c; c.outputs = o; c.numOutputs = 2; c.numFrames = 64; c.sampleRate = sr; for (int i = 0; i < 3; ++i) { p->process(c); p->slots_.round(); } }
    void put(int i, float v) { p->set(i, v); }
    void press(int i) { p->set(i, p->get(i) < 0.5f ? 1.0f : 0.0f); runN(block); }       // a key: any change is a press
    void prog(int i) { p->beginLoad(); p->keepSettings(); p->setProgram(i); p->giveSettingsBack(); p->endLoad(i); runN(block); }
    void on(int n, int v = 100, int ch = 0) { q.push_back(MidiEvent::noteOn(ch, n, v)); }
    void off(int n, int ch = 0) { q.push_back(MidiEvent::noteOff(ch, n)); }
    void run(double sec) { runN((long)(sec * sr)); }
    void beats(double b) { runN((long)std::llround(b * 60 / bpm * sr)); }
    void runN(long n)
    {
        while (n > 0)
        {
            const int k = (int)std::min<long>(n, sizes ? sizes() : block);
            const size_t at = L.size(); L.resize(at + (size_t)k); R.resize(at + (size_t)k);
            float* o[2] = {&L[at], &R[at]};
            mpc::ProcessContext c; c.outputs = o; c.numOutputs = 2; c.numFrames = k; c.sampleRate = sr;
            c.midi = q.data(); c.numMidiEvents = (int)q.size();
            c.transport.valid = true; c.transport.playing = playing; c.transport.bpm = bpm; c.transport.tempoValid = true; c.transport.ppqValid = true; c.transport.ppqPos = ppq;
            if (p->stateLoadPending_.exchange(false)) p->reset();
            if (run_files) p->slots_.round();
            p->process(c);
            if (playing) ppq += k * bpm / 60 / sr;
            q.clear(); n -= k;
        }
    }
    void clear() { L.clear(); R.clear(); }
    std::vector<uint8_t> save() { return p->internalSaveState(); }
    void load(const std::vector<uint8_t>& d) { p->beginLoad(); p->internalLoadState(d.data(), d.size()); p->endLoad(-1); }
    Step at(int part, int i) { return p->pat().get(part, i); }
    int lamp(int k) { return p->getInt(p_l1 + k); }
    int partLamp(int k) { return p->getInt(p_pl1 + k); }
    std::string text(int i) { std::string s; if (!p->formatValue(i, p->get(i), s)) s = p->param(i).display(p->get(i)); return s; }
    void pick(int part) { put(p_part, (float)part); runN(block); }
    // an empty pattern: no effect, no delay, no accent, the knobs stay where they are
    void bare() { prog(40); p->blankNow(); put(p_ddep, 0); put(p_acc, 0); put(p_knobs, 1); put(p_fxtype, 0); run(0.1); }
    void steps(int part, std::initializer_list<int> at, int pitch = 0) { for (int i : at) { Step s; s.on = true; s.pitch = pitch; p->pat().put(part, i, s); } }
    void hit(int part, int v = 100) { on(36 + part, v); }
    void knob(int part, int k, float plain) { put(TribalSamplez::prm(part, k), plain); }
    void sound(int part, int slot, const std::string& path) { p->slots_.setPath(slot, path); put(TribalSamplez::prm(part, oSmp), (float)slot); files(); runN(block); }
};
static double rms(const Buf& b, size_t a = 0, size_t e = (size_t)-1)
{ e = std::min(e, b.size()); double s = 0; for (size_t i = a; i < e; ++i) s += (double)b[i] * b[i]; return std::sqrt(s / std::max<size_t>(1, e - a)); }
static double peak(const Buf& b) { double m = 0; for (float x : b) m = std::max(m, (double)std::fabs(x)); return m; }
static double db(double x) { return 20 * std::log10(std::max(1e-9, x)); }
static bool finite(const Buf& b) { for (float x : b) if (!std::isfinite(x)) return false; return true; }

static std::vector<double> spectrum(const Buf& b, size_t at, size_t n = 32768)      // magnitudes, Blackman-Harris
{
    std::vector<std::complex<double>> a(n);
    for (size_t i = 0; i < n; ++i)
    {
        const double t = 2 * M_PI * i / n, w = 0.35875 - 0.48829 * cos(t) + 0.14128 * cos(2 * t) - 0.01168 * cos(3 * t);
        a[i] = (at + i < b.size() ? b[at + i] : 0) * w;
    }
    for (size_t i = 1, j = 0; i < n; ++i) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(a[i], a[j]); }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const std::complex<double> wl = std::polar(1.0, -2 * M_PI / len);
        for (size_t i = 0; i < n; i += len) { std::complex<double> w = 1; for (size_t k = 0; k < len / 2; ++k, w *= wl) { auto u = a[i + k], v = a[i + k + len / 2] * w; a[i + k] = u + v; a[i + k + len / 2] = u - v; } }
    }
    std::vector<double> m(n / 2); for (size_t i = 0; i < n / 2; ++i) m[i] = std::abs(a[i]); return m;
}
static double centroid(const Buf& b, size_t at, size_t n = 8192)
{ auto m = spectrum(b, at, n); double s = 0, t = 0; for (size_t i = 2; i < m.size(); ++i) { s += m[i] * i; t += m[i]; } return t > 0 ? s / t * 44100 / n : 0; }
static double peakHz(const Buf& b, size_t at, double sr = 44100)
{ const size_t n = 32768; auto m = spectrum(b, at, n); size_t k = 2; for (size_t i = 2; i + 1 < m.size(); ++i) if (m[i] > m[k]) k = i;
  const double a = std::log(m[k - 1] + 1e-12), c = std::log(m[k] + 1e-12), d = std::log(m[k + 1] + 1e-12); return (k + 0.5 * (a - d) / (a - 2 * c + d)) * sr / n; }

static void wav(const std::string& path, const Buf& L, const Buf& R)
{
    std::ofstream f(path, std::ios::binary);
    auto w4 = [&](uint32_t v) { f.write((char*)&v, 4); }; auto w2 = [&](uint16_t v) { f.write((char*)&v, 2); };
    const uint32_t n = (uint32_t)L.size() * 4;
    f.write("RIFF", 4); w4(36 + n); f.write("WAVEfmt ", 8); w4(16); w2(1); w2(2); w4(44100); w4(176400); w2(4); w2(16); f.write("data", 4); w4(n);
    for (size_t i = 0; i < L.size(); ++i) { w2((uint16_t)(int16_t)(clampf(L[i], -1, 1) * 32767)); w2((uint16_t)(int16_t)(clampf(R[i], -1, 1) * 32767)); }
}


static std::vector<double> onsets(const Buf& b, double sr, size_t from = 0, size_t silence = 300)          // times at which a sound starts after silence
{
    std::vector<double> t; size_t still = 1000;
    for (size_t i = from; i < b.size(); ++i) { if (std::fabs(b[i]) > 0.004f) { if (still > silence) t.push_back((double)(i - from) / sr); still = 0; } else ++still; }
    return t;
}
static double apart(const std::vector<double>& a, const std::vector<double>& b)       // the worst distance in ms, 999 when the counts differ
{ if (a.size() != b.size()) { std::printf("  (%zu onsets, %zu wanted)\n", a.size(), b.size()); return 999; } double m = 0; for (size_t i = 0; i < a.size(); ++i) m = std::max(m, std::fabs(a[i] - b[i])); return m * 1000; }

static int fails = 0, only = 0;
static bool part(int n) { return only == 0 || only == n; }
constexpr int kChecks = 17;
static void check(bool ok, const char* fmt, double a = 0, double b = 0)
{ char t[256]; std::snprintf(t, sizeof t, fmt, a, b); std::printf("%s: %s\n", ok ? "PASS" : "FAIL", t); std::fflush(stdout); if (!ok) ++fails; }

static std::string tmpDir() { mkdir("build", 0777); mkdir("build/probe", 0777); return "build/probe"; }
static std::string writeFile(const std::string& name, const Buf& L, const Buf& R, int rate = 44100)
{
    const std::string path = tmpDir() + "/" + name;
    std::ofstream f(path, std::ios::binary);
    auto w4 = [&](uint32_t v) { f.write((char*)&v, 4); }; auto w2 = [&](uint16_t v) { f.write((char*)&v, 2); };
    const int ch = R.empty() ? 1 : 2; const uint32_t n = (uint32_t)L.size() * 4 * ch;
    f.write("RIFF", 4); w4(36 + n); f.write("WAVEfmt ", 8); w4(16); w2(3); w2((uint16_t)ch); w4((uint32_t)rate); w4((uint32_t)(rate * 4 * ch)); w2((uint16_t)(4 * ch)); w2(32); f.write("data", 4); w4(n);
    for (size_t i = 0; i < L.size(); ++i) { f.write((const char*)&L[i], 4); if (ch == 2) f.write((const char*)&R[i], 4); }
    return path;
}
static Buf tone(double hz, double sec, float amp = 0.5f) { Buf b((size_t)(sec * 44100)); for (size_t i = 0; i < b.size(); ++i) b[i] = amp * (float)std::sin(2 * M_PI * hz * i / 44100); return b; }
static double jumps(const Buf& b) { double j = 0; for (size_t i = 1; i < b.size(); ++i) j = std::max(j, (double)std::fabs(b[i] - b[i - 1])); return j; }

static void checkT(bool ok, const char* text) { std::printf("%s: %s\n", ok ? "PASS" : "FAIL", text); std::fflush(stdout); if (!ok) ++fails; }
static std::string tClick;                            // the timing tests' sound: 100 samples of 2 kHz
static void tSetup2(Rig& r) { r.p->blankNow(); r.sound(P1, 30, tClick); r.put(p_fxtype, 0); r.put(p_ddep, 0); }
static void tSetup(Rig& r)
{
    if (tClick.empty()) { Buf c = tone(2000, 100.0 / 44100, 0.8f); c.resize(600, 0.0f); tClick = writeFile("tick" + std::to_string(only) + ".wav", c, {}); }
    r.bare(); tSetup2(r); r.run(0.05);
}
static void tLen(Rig& r, int len) { for (int q = 0; q < kParts; ++q) r.put(TribalSamplez::lenOf(q), (float)len); r.run(0.01); }
static void tStep(Rig& r, int i, int roll) { Step s; s.on = true; s.roll = roll; r.p->pat().put(P1, i, s); }
static void tRollOn(Rig& r) { r.put(TribalSamplez::prm(P1, oRoll), 1); r.run(0.01); }
#include "timing.h"

struct HostCount { long all = 0; static HostCount& it() { static HostCount h; return h; } };

int main(int argc, char** argv)
{
    const std::string mode = argc > 1 ? argv[1] : "";
    const int first = argc > 2 ? std::atoi(argv[2]) : 0;
    if (mode == "--state")                                                      // what the panel shows a moment into the first pattern, for the skin's pictures
    {
        Rig r; r.prog(first); r.run(3); r.press(p_play); r.beats(2.03);
        std::printf("{\n");
        for (int i = 0; i < Count; ++i) std::printf(" \"%s\": %.4f, \"%s_text\": \"%s\"%s\n", r.p->param(i).id.c_str(), r.p->get(i), r.p->param(i).id.c_str(), r.text(i).c_str(), i + 1 < Count ? "," : "");
        std::printf("}\n");
        return 0;
    }
    if (mode == "--level")                                                      // name, loudest second, peak, left/right, then loudness and brightness of each part alone
    {
        for (int i = first; i < kFactoryCount; i += std::atoi(argv[3]))
        {
            Rig r; r.prog(i); r.run(0.1); r.clear(); r.press(p_play); r.beats(16);
            double best = 0;
            for (size_t a = 0; a + 44100 < r.L.size(); a += 11025) best = std::max(best, std::sqrt((std::pow(rms(r.L, a, a + 44100), 2) + std::pow(rms(r.R, a, a + 44100), 2)) / 2));
            std::printf("%s\t%.2f\t%.3f\t%+.2f", kFactory[i].name, db(best), std::max(peak(r.L), peak(r.R)), db(rms(r.L) / rms(r.R)));
            for (int k = 0; k < kSounds; ++k)
            {
                Rig m; m.prog(i); m.run(0.1);
                for (int q = 0; q < kSounds; ++q) if (q != k) m.put(TribalSamplez::muteOf(q), 1);
                m.put(p_ddep, 0); m.clear(); m.press(p_play); m.beats(16); double top = 0; size_t at = 0;
                for (size_t a = 0; a + 4410 < m.L.size(); a += 1102) { const double x = std::sqrt((std::pow(rms(m.L, a, a + 4410), 2) + std::pow(rms(m.R, a, a + 4410), 2)) / 2); if (x > top) { top = x; at = a; } }
                Buf both(m.L); for (size_t j = 0; j < both.size(); ++j) both[j] += m.R[j];
                std::printf("\t%.2f\t%.0f", db(top), centroid(both, at, 4096));
            }
            std::printf("\n");
        }
        return 0;
    }
    if (mode == "--wav")
    {
        for (int i = std::atoi(argv[3]); i < kFactoryCount; i += std::atoi(argv[4]))
        {
            Rig r; r.prog(i); r.run(0.1); r.clear(); r.press(p_play); r.beats(16);
            char n[96]; std::snprintf(n, sizeof n, "/%02d %s.wav", i + 1, kFactory[i].name); wav(argv[2] + std::string(n), r.L, r.R);
        }
        return 0;
    }
    if (mode == "--choices")                                                    // every effect and every factory sound, loudest 400 ms
    {
        auto top = [](Rig& r) { double best = 0; for (size_t a = 0; a + 17640 < r.L.size(); a += 4410) best = std::max(best, std::sqrt((std::pow(rms(r.L, a, a + 17640), 2) + std::pow(rms(r.R, a, a + 17640), 2)) / 2)); return db(best); };
        for (int t = 0; t < (int)gcfx::kTypes; ++t)
        {
            Rig r; r.prog(0); r.run(0.1); for (int q = 0; q < 3; ++q) r.put(TribalSamplez::prm(q, Fx), 1); r.put(p_fxtype, (float)t); r.run(0.1); r.clear(); r.press(p_play); r.beats(8);
            std::printf("effect %-10s %6.1f dB  peak %.2f\n", r.text(p_fxtype).c_str(), top(r), std::max(peak(r.L), peak(r.R)));
        }
        for (int i = 0; i < 40; ++i)
        {
            static const char* names[40] = {"Air Swell", "Bass Growl", "Bass Round", "Blip Up", "Chord Wide", "Clang", "Clap Room", "Clap Short", "Conga Bop", "Cow Pipe", "Crash Mist", "Glass Bell", "Hat Closed", "Hat Open", "Hat Soft", "Hat Tight", "Kick Deep", "Kick Hard", "Kick Punch", "Kick Soft", "Loop Haze 90bpm", "Loop Keys 100bpm", "Loop Run 125bpm", "Loop Strut 100bpm", "Organ Hit", "Pluck", "Rim Tick", "Scratch Up", "Shaker", "Snare Dry", "Snare Snap", "Snare Wide", "Stab Minor", "Sub Boom", "Sweep Down", "Tom High", "Tom Low", "Vox Ah", "Wood Tap", "Zap Fall"};
            Rig r; r.bare(); r.sound(P2, 30, std::string("Content/Samples/") + names[i] + ".wav"); r.clear(); r.hit(P2, 100); r.run(2.0);
            std::printf("sound %-20s %6.1f dB  peak %.2f\n", names[i], top(r), peak(r.L));
        }
        return 0;
    }
    if (mode == "--parts") { std::printf("%d\n", kChecks); return 0; }
    if (mode == "--part") only = first;

    if (part(1))        // silent until played; Stop and all-notes-off end everything
    {
        double loud = 0;
        for (int i = 0; i < kFactoryCount; ++i) { Rig r; r.prog(i); r.clear(); r.run(0.3); loud = std::max(loud, std::max(peak(r.L), peak(r.R))); }
        check(loud < 1e-7, "every program is silent until it is played: peak %.6f", loud);
        for (int how = 0; how < 3; ++how)
        {
            Rig r; r.prog(0); r.put(p_fxtype, 0); r.put(p_edit1, 127); r.put(p_edit2, 127); r.put(p_p2_fx, 1); r.put(p_ddep, 100); r.press(p_play); r.beats(6);
            if (how == 0) r.press(p_stop); else if (how == 1) r.q.push_back(MidiEvent::cc(0, 123, 0)); else r.playing = false;
            if (how == 2) { r.press(p_stop); r.playing = true; r.press(p_play); r.beats(2); r.playing = false; }
            r.runN(1323); r.clear(); r.run(2);
            check(peak(r.L) < 1e-4 && peak(r.R) < 1e-4, how == 0 ? "Stop ends voices, effect and delay: %.6f after 30 ms" : how == 1 ? "All notes off ends everything: %.6f" : "the MPC stopping ends everything: %.6f", peak(r.L));
        }
        { Rig r; r.prog(0); r.clear(); r.press(p_play); r.beats(8); check(rms(r.L) > 0.02, "and it sounds when played: rms %.3f", rms(r.L)); }
    }
    if (part(2))        // the pitch knob
    {
        const float knobs[] = {0, 6, 39, 63, -7, -40, -64}, semis[] = {0, 1, 12, 24, -1, -12, -24};
        double worst = 0, table = 0;
        const std::string file = writeFile("sine440.wav", tone(440, 6.0), Buf());
        for (int k = 0; k < 7; ++k)
        {
            table = std::max(table, (double)std::fabs(semisOf(knobs[k]) - semis[k]));
            Rig r; r.bare(); r.sound(P2, 30, file); r.knob(P2, Pitch, knobs[k]); r.runN(400); r.clear(); r.hit(P2); r.run(1.2);
            worst = std::max(worst, std::fabs(1200 * std::log2(peakHz(r.L, 4410) / (440 * std::pow(2.0, semis[k] / 12.0)))));
        }
        check(table < 1e-4, "the knob's published points: 0, +1, +12, +24, -1, -12, -24 (off %.4f)", table);
        check(worst < 2, "and the sound follows: worst %.2f cents", worst);
        { Rig r; r.bare(); r.sound(P2, 30, file); r.put(p_trans, 7); r.put(p_notes, 2); r.pick(P2); r.runN(400); r.clear(); r.on(65); r.run(1.0);
          const double c = 1200 * std::log2(peakHz(r.L, 4410) / (440 * std::pow(2.0, 12 / 12.0))); check(std::fabs(c) < 2, "Tune All and the keys add in semitones: %.2f cents", c); }
    }
    if (part(3))        // played above its pitch a sound does not alias
    {
        double worst = -200, keep = 0;
        for (double hz : {6000.0, 9000.0, 13000.0, 17000.0, 20000.0})
        {
            const std::string file = writeFile("hi.wav", tone(hz, 6.0, 0.5f), Buf());
            for (float k : {6.0f, 20.0f, 39.0f, 50.0f, 63.0f})
            {
                Rig r; r.bare(); r.sound(P2, 30, file); r.knob(P2, Pitch, k); r.runN(400); r.clear(); r.hit(P2); r.run(1.0);
                const double out = hz * std::pow(2.0, semisOf(k) / 12.0);
                const double level = db(rms(r.L, 8000, 40000) / (0.5 / std::sqrt(2.0)));
                if (out > 22600) worst = std::max(worst, level);
            }
        }
        check(worst < -50, "what would fold back is at least 50 dB down: %.1f dB", worst);
        { const std::string file = writeFile("mid.wav", tone(3000, 6.0, 0.5f), Buf()); Rig r; r.bare(); r.sound(P2, 30, file); r.knob(P2, Pitch, 63); r.runN(400); r.clear(); r.hit(P2); r.run(1.0);
          keep = db(rms(r.L, 8000, 40000) / (0.5 / std::sqrt(2.0))); check(keep > -1.5, "and what belongs stays: 3 kHz two octaves up %.2f dB", keep); }
    }
    if (part(4))        // the slice part follows the tempo
    {
        // a loop of one bar at 120 with a click at every sixteenth, each a different height
        const int n = 88200; Buf loop((size_t)n, 0.0f);
        for (int k = 0; k < 16; ++k) for (int i = 0; i < 200; ++i) loop[(size_t)(k * n / 16 + i)] = (float)(0.9 * std::sin(i * 0.9) * std::exp(-i / 40.0));
        const std::string file = writeFile("clicks 120bpm.wav", loop, Buf());
        for (double bpm : {80.0, 120.0, 160.0})
        {
            Rig r; r.bpm = bpm; r.bare(); r.sound(Slice, 30, file); r.put(p_slices, 16); for (int i = 0; i < 16; ++i) r.steps(Slice, {i});
            r.clear(); r.press(p_play); r.beats(3.9);
            std::vector<double> want; for (int k = 0; k < 16; ++k) want.push_back(k * 0.25 * 60 / bpm);
            { auto o = onsets(r.L, 44100, 0, 150); if (o.size() != 16) { for (size_t i = 0; i < 24 && i < o.size(); ++i) std::printf("    %.5f", o[i]); std::printf("\n"); } }
            check(apart(onsets(r.L, 44100, 0, 150), want) < 1.0, "16 pieces at %.0f BPM start on the sixteenths: worst %.3f ms", bpm, apart(onsets(r.L, 44100, 0, 150), want));
        }
        { Rig r; r.bare(); r.sound(Slice, 30, file); r.put(p_slices, 64); r.put(p_sens, 0); r.files(); const Sample* s = r.p->slots_.sample(30);
          check(s && s->onsets >= 14, "the hits are found: %.0f", s ? s->onsets : 0);
          double off = 0; for (int k = 0; k <= 16 && s; ++k) off = std::max(off, std::fabs(sliceAt(*s, 0, s->frames, 16, 100, k) - (double)k * s->frames / 16));
          check(off < 0.012 * 44100, "with the sensitivity up the cuts sit on the hits: worst %.0f samples from the grid", off);
          double mono = 1e9; for (int cnt : {16, 17, 33, 64}) for (int sens : {0, 50, 100}) for (int k = 0; k < cnt; ++k) mono = std::min(mono, sliceAt(*s, 0, s->frames, cnt, sens, k + 1) - sliceAt(*s, 0, s->frames, cnt, sens, k));
          check(mono > 0, "16 to 64 pieces never cross: shortest %.0f samples", mono); }
        { Rig r; r.bare(); r.sound(Slice, 30, file); r.knob(Slice, Pitch, 0); const std::string st = writeFile("tone loop.wav", tone(500, 2.0), Buf()); r.sound(Slice, 31, st);
          for (double bpm : {80.0, 160.0}) { r.bpm = bpm; r.put(p_tempo, 19); for (int i = 0; i < 16; ++i) r.steps(Slice, {i}); r.clear(); r.press(p_play); r.beats(4); r.press(p_stop); r.run(0.1);
            // one piece at a time: the phase starts again with each, so count the rising crossings inside the first
            size_t n = (size_t)(0.085 * 44100), first = 0, last = 0; int cycles = -1; for (size_t i = 201; i < n; ++i) if (r.L[i - 1] <= 0 && r.L[i] > 0) { if (cycles < 0) first = i; last = i; ++cycles; }
            const double c = 1200 * std::log2(cycles * 44100.0 / (double)(last - first) / 500);
            check(std::fabs(c) < 8, "a sliced tone keeps its pitch at %.0f BPM: %.2f cents", bpm, c); } }
    }
    if (part(5))        // the pairs that share a voice
    {
        const std::string lo = writeFile("low.wav", tone(300, 2.0), Buf()), hi = writeFile("high.wav", tone(3000, 2.0), Buf());
        for (int pair = 0; pair < 3; ++pair)
        {
            const int a = pair == 0 ? P6A : pair == 1 ? P7A : P1, b = pair == 0 ? P6B : pair == 1 ? P7B : P2;
            Rig r; r.bare(); r.sound(a, 30, lo); r.sound(b, 31, hi); r.clear(); r.hit(a); r.run(0.2); r.hit(b); r.run(0.4);
            const double left = db(std::abs(spectrum(r.L, 13230, 8192)[(size_t)(300.0 * 8192 / 44100 + 0.5)]) / std::abs(spectrum(r.L, 0, 8192)[(size_t)(300.0 * 8192 / 44100 + 0.5)]));
            if (pair < 2) check(left < -40, "%.0f: the second of a pair cuts the first: %.0f dB left", pair == 0 ? 6 : 7, left); else check(left > -3, "parts 1 and 2 sound together: %.1f dB", left, 0);
            r.clear(); r.hit(a); r.run(0.3);
            if (pair < 2) check(db(std::abs(spectrum(r.L, 4410, 8192)[(size_t)(3000.0 * 8192 / 44100 + 0.5)])) < 0, "and the other way round", 0);
        }
    }
    if (part(6))        // no clicks
    {
        const std::string t = writeFile("tone200.wav", tone(200, 3.0), Buf());
        const double slope = 2 * M_PI * 200 / 44100 * 0.5;
        Rig r; r.bare(); r.sound(P2, 30, t); r.clear(); for (int i = 0; i < 12; ++i) { r.hit(P2); r.run(0.0713); }
        check(jumps(r.L) < slope * 2.6, "hit again while it sounds: largest step %.4f (the tone's own %.4f)", jumps(r.L), slope);
        r.clear(); r.hit(P2); r.run(0.2); r.put(TribalSamplez::muteOf(P2), 1); r.run(0.2); check(jumps(r.L) < slope * 2.6, "Mute: %.4f", jumps(r.L));
        r.put(TribalSamplez::muteOf(P2), 0); r.clear(); r.hit(P2); r.run(0.2); r.press(p_stop); r.run(0.2); check(jumps(r.L) < slope * 2.6, "Stop: %.4f", jumps(r.L));
        r.clear(); r.knob(P2, Start, 30); r.knob(P2, End, 70); r.hit(P2); r.run(1.0); check(jumps(r.L) < 0.02, "Start and End in the middle of a wave: %.4f", jumps(r.L));
        r.clear(); r.knob(P2, Rev, 1); r.hit(P2); r.run(1.0); check(jumps(r.L) < 0.02 && rms(r.L) > 0.01, "Reverse: %.4f, rms %.3f", jumps(r.L), rms(r.L));
        { Rig s; s.bare(); s.sound(Slice, 30, t); for (int i = 0; i < 16; ++i) s.steps(Slice, {i}); s.clear(); s.press(p_play); s.beats(8); check(jumps(s.L) < slope * 2.6, "the seams of 16 pieces: %.4f", jumps(s.L)); }
        { Rig s; s.bare(); s.sound(P2, 30, t); const std::string st = writeFile("ramp.wav", tone(100, 1.0), tone(1000, 1.0)); s.sound(P1, 31, st); s.clear(); s.hit(P1); s.run(0.5);
          check(std::fabs(peakHz(s.L, 0) - 100) < 3 && std::fabs(peakHz(s.R, 0) - 1000) < 3, "part 1 keeps a stereo sound's sides: %.0f and %.0f Hz", peakHz(s.L, 0), peakHz(s.R, 0));
          s.sound(P2, 31, st); s.run(1); s.clear(); s.hit(P2); s.run(0.5); Buf d(s.L); for (size_t i = 0; i < d.size(); ++i) d[i] -= s.R[i]; check(rms(d) < 1e-5, "part 2 plays it in mono: difference %.6f", rms(d)); }
    }
    if (part(7))        // resampling and the null test
    {
        Rig r; r.bare(); r.p->slots_.folder(".");
        const std::string a = writeFile("kickish.wav", tone(90, 0.3), Buf()), b = writeFile("st.wav", tone(500, 0.2, 0.3f), tone(700, 0.2, 0.3f));
        r.sound(P2, 30, a); r.sound(P1, 31, b); r.run(0.2); r.pick(P2); r.press(p_resamp); r.run(0.3); r.clear();
        r.hit(P2); r.hit(P1); r.run(0.6); const Buf wasL = r.L, wasR = r.R; r.press(p_resamp); r.run(0.1); r.files();
        const std::string made = r.p->slots_.path(24);
        check(!made.empty(), "resample lands in the first free slot: %.0f", made.empty() ? 0 : 25);
        r.sound(P3, 24, made); r.knob(P3, Level, 100); r.knob(P3, Pan, 0); r.put(TribalSamplez::prm(P1, oSmp), 24); r.files(); r.run(1.0); r.clear(); r.hit(P1); r.run(0.6);
        double err = 0; const size_t m = std::min(wasL.size(), r.L.size()) - 400;
        size_t i0 = 0; while (i0 < m && std::fabs(wasL[i0]) < 1e-5f && std::fabs(wasR[i0]) < 1e-5f) ++i0;       // recording starts at the first sound
        for (size_t i = 0; i + i0 < m; ++i) err = std::max(err, (double)std::max(std::fabs(wasL[i + i0] - r.L[i]), std::fabs(wasR[i + i0] - r.R[i])));
        check(err < 1e-4, "null test: the slot played back differs by %.1f dB at worst", db(err));
        const std::string one = r.p->slots_.path(24);
        r.pick(P2); r.press(p_resamp); r.hit(P2); r.run(0.3); r.press(p_resamp); r.run(0.1); r.files();
        check(r.p->slots_.path(25) != one && fileExists(one), "a second take gets its own file and slot; the first stays", 0);
        { Rig s; s.prog(0); s.pick(P2); s.press(p_resamp); s.press(p_play); s.beats(5.0); s.run(0.1); check(s.p->sampling_ == 0, "with the sequencer running it takes one pass of the pattern and stops: state %.0f", s.p->sampling_);
          check(std::fabs(s.p->slots_.recorded() - 4 * 0.5 * 44100) < 64, "that is %.0f samples of one bar at 120", s.p->slots_.recorded()); }
        { Rig s; s.bare(); s.sound(P2, 30, writeFile("long.wav", tone(200, 14.0), Buf())); s.pick(P2); s.press(p_resamp); s.hit(P2); s.run(11.0); check(s.p->sampling_ == 0 && s.p->slots_.recorded() == 441000, "it stops at its limit of 10 s: %.0f samples", s.p->slots_.recorded()); }
        for (int i = 0; i < kSlots; ++i) if (r.p->slots_.path(i).find("Resample") != std::string::npos) std::remove(r.p->slots_.path(i).c_str());
    }
    if (part(8))        // files: hostile, huge, missing, too many
    {
        Rig r; r.bare();
        auto raw = [&](const std::string& name, const std::string& bytes) { const std::string p = tmpDir() + "/" + name; std::ofstream(p, std::ios::binary).write(bytes.data(), (long)bytes.size()); return p; };
        std::string lie("RIFF\xff\xff\xff\xffWAVEfmt \x10\0\0\0\x01\0\x01\0\x44\xac\0\0\x88\x58\x01\0\x02\0\x10\0data\xff\xff\xff\x7f", 44);
        const std::string bad[] = {raw("garbage.wav", std::string(5000, 'x')), raw("empty.wav", ""), raw("lie.wav", lie), raw("cut.wav", lie.substr(0, 30)), writeFile("silent.wav", Buf(4000, 0.0f), Buf())};
        int loaded = 0; for (const std::string& f : bad) { r.sound(P2, 30, f); loaded += r.p->slots_.sample(30) != nullptr; r.hit(P2); r.run(0.1); }
        check(loaded == 0 && finite(r.L), "garbage, empty, lying and silent files are refused: %.0f loaded", loaded);
        r.sound(P2, 30, "nowhere/Gone Loop.wav"); check(r.p->slots_.name(30) == "?Gone Loop", "a missing file is shown by its name", 0);
        r.sound(P2, 30, writeFile("huge.wav", tone(100, 45.0), Buf()));
        check(r.p->slots_.sample(30) && r.p->slots_.sample(30)->frames == 30 * 44100, "a long file gives its first 30 s: %.0f samples", r.p->slots_.sample(30) ? r.p->slots_.sample(30)->frames : 0);
        const std::string big = writeFile("big.wav", tone(100, 30.0), tone(120, 30.0));
        for (int i = 24; i < 32; ++i) r.p->slots_.setPath(i, big);
        r.files(); check(r.p->slots_.sample(31) != nullptr && r.p->slots_.used(-1) < kMemoryCap, "the same file in eight slots is kept once: %.0f samples held", (double)r.p->slots_.used(-1));
        for (int i = 24; i < 32; ++i) r.p->slots_.setPath(i, writeFile("big" + std::to_string(i) + ".wav", tone(100, 30.0), tone(120, 30.0)));
        r.files(); check(r.p->slots_.used(-1) <= kMemoryCap && r.p->slots_.name(24)[0] == '?', "past the memory cap a file is refused: %.0f of %.0f samples", (double)r.p->slots_.used(-1), (double)kMemoryCap);
        { Rig l; l.prog(0); l.press(p_play); for (int i = 0; i < 200; ++i) { l.p->slots_.setPath(i % 24, i % 3 ? std::string("@") + kPreload[(i * 7) % 24] : std::string()); l.p->slots_.setPath((i + 5) % 24, big); l.run(0.05); }
          check(finite(l.L) && finite(l.R) && peak(l.L) <= 1.0 && rms(l.L) > 0.003, "200 file changes under a running pattern: rms %.3f, peak %.2f", rms(l.L), peak(l.L)); }
        for (int i = 24; i < 32; ++i) std::remove((tmpDir() + "/big" + std::to_string(i) + ".wav").c_str());
    }
    if (part(9))        // the state, with files missing
    {
        Rig a; a.prog(3); const std::string t = writeFile("mine.wav", tone(300, 0.5), Buf()); a.sound(P2, 30, t); a.p->slots_.setPath(31, "gone/away.wav"); a.files();
        a.knob(P2, Pitch, 17); a.put(p_edit1, 99); a.run(0.1); Step s; s.on = true; s.pitch = 5; a.p->pat().put(P2, 7, s);
        const auto d = a.save();
        Rig b; b.load(d); b.files(); b.run(0.2);
        check(b.p->slots_.path(30) == t && b.p->slots_.path(31) == "gone/away.wav" && b.p->slots_.sample(30), "the slots come back, the missing one by name", 0);
        check(b.p->getInt(p_p2_pitch) == 17 && b.p->getInt(p_edit1) == 99 && b.at(P2, 7).pitch == 5, "and the sound and the steps", 0);
        std::remove(t.c_str()); Rig c; c.load(d); c.files(); c.run(0.2); c.press(p_play); c.beats(4);
        check(c.p->slots_.name(30) == "?mine" && finite(c.L) && rms(c.L) > 0.003, "with the file gone the rest still plays", 0);
        const auto again = c.save(); check(again == d || again.size() == d.size(), "and saving again keeps its path: %.0f and %.0f bytes", (double)d.size(), (double)again.size());
        for (size_t cut = 0; cut < d.size(); cut += 37) { Rig e; e.load(std::vector<uint8_t>(d.begin(), d.begin() + cut)); e.run(0.01); }
        check(true, "cut-off projects load without harm", 0);
    }
    if (part(9))        // the Banks folder in the plugin's own folder, on the Sample Bank knob: no touch screen needed
    {
        namespace fs = std::filesystem;
        const std::string dir = tmpDir() + "/banktest";
        fs::remove_all(dir); fs::create_directories(dir + "/Content/Banks/In"); fs::create_directories(dir + "/Banks");
        writeFile("banktest/Content/Banks/Alpha.wav", tone(220, 0.5), Buf()); writeFile("banktest/Content/Banks/In/Beta.wav", tone(330, 0.5), Buf());
        writeFile("banktest/Banks/Own.wav", tone(440, 0.5), Buf()); { std::ofstream(dir + "/Content/Banks/Bad.wav") << "RIFFjunk"; }
        auto has = [](Rig& r, int slot, const char* name) { return r.p->slots_.path(slot).find(name) != std::string::npos; };
        auto turn = [](Rig& r, int n) { r.put(p_sbank, (float)n); r.run(0.6); };
        std::vector<uint8_t> kept; int one = 0, two = 0;
        {
            Rig r; r.bare(); r.p->slots_.folder(dir); r.run(2.1); r.pick(P2); r.run(0.3);
            two = r.p->getInt(TribalSamplez::prm(P2, oSmp)); one = r.p->getInt(TribalSamplez::prm(P1, oSmp));
            check(r.text(p_sbank) == "None", "Sample Bank is at None for a built-in sound", 0);
            turn(r, 1); check(has(r, two, "Alpha") && r.text(p_sbank) == "Alpha", "1 loads the first file into the chosen part's slot", 0);
            r.clear(); r.hit(P2); r.run(0.3); check(rms(r.L) > 0.003, "and it sounds: rms %.3f", rms(r.L));
            turn(r, 3); check(has(r, two, "Beta"), "a file in a folder inside", 0);
            turn(r, 4); check(has(r, two, "Own") && r.text(p_sbank) == "Own", "a Banks folder straight in the plugin's folder", 0);
            turn(r, 2); check(has(r, two, "Own") && r.p->slots_.text(Slots::TStatus).find("Cannot use") == 0, "a broken file changes nothing and says so", 0);
            turn(r, 70); check(has(r, two, "Own") && r.text(p_sbank) == "--", "past the last file nothing changes", 0);
            r.pick(P1); r.run(0.3); check(r.p->getInt(p_sbank) == 0 && !has(r, one, "Own"), "another part: the knob shows its slot, nothing loads", 0);
            turn(r, 1); check(has(r, one, "Alpha") && has(r, two, "Own"), "and loads into that slot only", 0);
            r.pick(P2); r.run(0.3); check(r.p->getInt(p_sbank) == 4 && has(r, two, "Own"), "back: the knob shows the first part's file", 0);
            r.pick(kAccent); r.run(0.3); turn(r, 1); check(r.p->getInt(p_sbank) == 0 && has(r, two, "Own") && has(r, one, "Alpha"), "Accent has no slot: nothing loads", 0);
            r.pick(P2); r.run(0.3); kept = r.save();
        }
        fs::remove(dir + "/Content/Banks/Bad.wav");                       // the files after it move down one
        {
            Rig r; r.p->slots_.folder(dir); r.load(kept); r.run(2.5);
            check(has(r, two, "Own") && has(r, one, "Alpha") && r.p->getInt(p_sbank) == 3 && r.text(p_sbank) == "Own", "a project brings file and knob back, at its new number: %.0f", r.p->getInt(p_sbank));
            r.p->slots_.setPath(two, "Content/Samples/nothing.wav"); r.run(0.6); check(r.p->getInt(p_sbank) == 0, "a file from elsewhere puts the knob at None", 0);
        }
        fs::remove_all(dir);
    }
    if (part(10))       // the sequencer: lengths, rolls, motion, song-less turns, MIDI notes
    {
        const std::string click = writeFile("tick.wav", [] { Buf b(600, 0.0f); for (int i = 0; i < 400; ++i) b[(size_t)i] = (float)(0.8 * std::sin(i * 0.8) * std::exp(-i / 80.0)); return b; }(), Buf());
        for (int bs : {32, 128, 512})
        {
            Rig r; r.block = bs; r.bare(); r.sound(P2, 30, click); r.steps(P2, {0, 4, 8, 12}); r.clear(); r.press(p_play); r.beats(3.9);
            std::vector<double> want = {0, 0.5, 1.0, 1.5}; if (onsets(r.L, 44100).size() != 4) { for (double t : onsets(r.L, 44100)) std::printf("   %.5f", t); std::printf("  len %zu\n", r.L.size()); }
            check(apart(onsets(r.L, 44100), want) < 0.05, "steps on the beat in blocks of %.0f: worst %.3f ms", bs, apart(onsets(r.L, 44100), want));
        }
        { Rig r; r.bare(); r.sound(P2, 30, click); r.steps(P2, {0}); r.put(TribalSamplez::prm(P2, oRoll), 1); r.put(p_rtype, 2); r.clear(); r.press(p_play); r.beats(1); check(onsets(r.L, 44100, 0, 800).size() == 4, "Roll of 4: %.0f hits in the step", (double)onsets(r.L, 44100, 0, 800).size()); }
        { Rig r; r.bare(); r.sound(P2, 30, click); r.put(p_scale, 3); r.steps(P2, {0, 1, 2}); r.clear(); r.press(p_play); r.beats(0.9); std::vector<double> want = {0, 1.0 / 12, 2.0 / 12}; check(apart(onsets(r.L, 44100, 0, 800), want) < 0.05, "16th triplets: %.3f ms", apart(onsets(r.L, 44100, 0, 800), want)); }
        { Rig r; r.bare(); r.sound(P2, 30, writeFile("t.wav", tone(1000, 8.0), Buf())); r.steps(P2, {0}); r.press(p_play); r.press(p_rec); r.run(0.1); r.knob(P2, Pitch, 39); r.beats(5); r.press(p_rec);
          check(r.p->getInt(TribalSamplez::prm(P2, oMot)) == 1 && r.p->pat().motion(P2 * kKnobs + Pitch, 8) > 0, "a knob turned while recording becomes motion", 0); }
        { Rig r; r.bare(); r.put(p_edit1, 10); r.press(p_play); r.press(p_rec); r.run(0.1); r.put(p_edit1, 100); r.beats(5); check(r.p->getBool(p_fxmot) && r.p->pat().motion(kFxMoves, 8) > 0, "so do the effect's two edits", 0); }
        for (int mode2 = 0; mode2 < 3; ++mode2) { Rig r; r.bare(); r.put(p_notes, (float)mode2); r.clear(); r.on(mode2 == 0 ? 37 : mode2 == 1 ? 38 : 60); r.pick(P2); r.on(mode2 == 0 ? 37 : mode2 == 1 ? 38 : 60); r.run(0.5); check(rms(r.L) > 0.005, "MIDI notes mode %.0f plays", mode2); }
        { Rig r; r.prog(0); r.press(p_play); for (int k = 0; k < 16; ++k) { r.press(p_pk1 + k); r.run(0.05); } for (int k = 0; k < 16; ++k) { r.press(p_shift); r.press(p_st1 + k); r.run(0.05); } check(finite(r.L), "every part key and every Shift function", 0); }
        { Rig r; r.prog(0); r.put(p_learn, 2); r.run(0.05); r.on(50); r.run(0.05); r.off(50); r.run(0.05); check(r.p->getInt(p_pad0 + 1) == 50 && r.p->pads_.translate(50) == 37, "PADS: hit a pad and it takes the sound", 0); r.put(p_learn, 11); r.run(0.05); check(r.p->getInt(p_pad0 + 1) == 37, "Reset All", 0); }
    }
    if (part(11))       // the effects, each at its ends
    {
        for (int t = 0; t < (int)gcfx::kTypes; ++t)
        {
            auto rp = std::make_unique<gcfx::Rack>(); gcfx::Rack& rack = *rp; rack.size(44100);
            double top = 0, heard = 0; bool ok = true;
            Rng rng;
            for (int sec = 0; sec < 30; ++sec)
            {
                rack.set(t, sec % 3 == 0 ? 0 : sec % 3 == 1 ? 1 : 0.5f, (sec / 3) % 3 == 0 ? 0 : (sec / 3) % 3 == 1 ? 1 : 0.5f);
                Buf l(44100), r(44100);
                for (int i = 0; i < 44100; ++i) l[(size_t)i] = r[(size_t)i] = sec % 5 == 4 ? 0.0f : (i % 4410 < 2000 ? rng.uni() * 1.2f - 0.6f : 0.6f * (float)std::sin(i * 0.031));
                for (int at = 0; at < 44100; at += 16) rack.run(&l[(size_t)at], &r[(size_t)at], std::min(16, 44100 - at));
                ok = ok && finite(l) && finite(r); top = std::max(top, peak(l)); heard = std::max(heard, rms(l));
            }
            check(ok && top < 12 && heard > 0.02, "effect %.0f at its ends for 30 s: peak %.2f", t, top);
        }
        // switching type under sound does not step
        { auto rp = std::make_unique<gcfx::Rack>(); gcfx::Rack& rack = *rp; rack.size(44100); double j = 0, was = 0; for (int i = 0; i < 44100; i += 16) { float l[16], r[16]; for (int k = 0; k < 16; ++k) l[k] = r[k] = 0.4f * (float)std::sin((i + k) * 0.0285); rack.set((i / 4410) % 11, 0.5f, 0.0f); rack.run(l, r, 16); for (int k = 0; k < 16; ++k) { if (std::fabs(l[k] - was) > 0.1) std::printf("   step %.3f at %d type %d\n", std::fabs(l[k] - was), i + k, rack.type()); j = std::max(j, std::fabs(l[k] - was)); was = l[k]; } }
          check(j < 0.2, "changing the type under sound: largest step %.3f", j); }
        for (float e : {96.0f / 127, 1.0f}) { auto rp = std::make_unique<gcfx::Rack>(); gcfx::Rack& rack = *rp; rack.size(44100); Buf l(88200), r; for (size_t i = 0; i < l.size(); ++i) l[i] = 0.5f * (float)std::sin(2 * M_PI * 15000 * i / 44100.0); r = l; rack.set(gcfx::PitchShift, e, 0); for (size_t at = 0; at < l.size(); at += 16) rack.run(&l[at], &r[at], (int)std::min<size_t>(16, l.size() - at));
          check(db(rms(l, 20000) / 0.3536) < -50, "Pitch Shft up folds nothing back: 15 kHz at Edit 1 %.0f leaves %.1f dB", e * 127, db(rms(l, 20000) / 0.3536)); }
        { auto rp = std::make_unique<gcfx::Rack>(); gcfx::Rack& rack = *rp; rack.size(44100); Buf l = tone(400, 2.0), r = l; rack.set(gcfx::PitchShift, 1.0f, 0); for (size_t at = 0; at < l.size(); at += 16) rack.run(&l[at], &r[at], (int)std::min<size_t>(16, l.size() - at)); check(std::fabs(1200 * std::log2(peakHz(l, 20000) / 1600)) < 60, "and two octaves up is two octaves: %.0f Hz from 400", peakHz(l, 20000)); }
    }
    if (part(12))       // a storm of hands
    {
        Rig r; r.prog(0); Rng rng; rng.s = 77; bool ok = true; double top = 0;
        for (int i = 0; i < 4000 && ok; ++i)
        {
            const int what = (int)(rng.next() % 10);
            if (what < 4) { const int id = (int)(rng.next() % (unsigned)p_d1); r.put(id, r.p->param(id).toPlain(rng.uni())); }
            else if (what < 6) r.press((int)(p_st1 + rng.next() % 16));
            else if (what == 6) r.on((int)(rng.next() % 128), 1 + (int)(rng.next() % 127));
            else if (what == 7) r.prog((int)(rng.next() % 32));
            else if (what == 8) { if (i % 7 == 0) r.load(r.save()); else r.playing = !r.playing, r.ppq = rng.uni() * 64; }
            r.runN(1 + (long)(rng.next() % 700));
            if (r.L.size() > 40000) { ok = finite(r.L) && finite(r.R); top = std::max({top, peak(r.L), peak(r.R)}); r.clear(); }
        }
        check(ok && top <= 1.0, "4000 random keys, knobs, notes, jumps and loads: peak %.3f", top);
        for (double sr : {48000.0, 96000.0}) { Rig s; s.sr = sr; s.p->internalSetSampleRate(sr); s.files(); s.prog(0); s.press(p_play); s.beats(4); check(finite(s.L) && rms(s.L) > 0.02, "at %.0f Hz: rms %.3f", sr, rms(s.L)); }
    }
    if (part(13))       // levels of the patterns
    {
        double lo = 0, hi = -200, top = 0;
        for (int i = 0; i < kFactoryCount; ++i)
        {
            Rig r; r.prog(i); r.run(0.1); r.clear(); r.press(p_play); r.beats(16); double best = 0;
            for (size_t a = 0; a + 44100 < r.L.size(); a += 11025) best = std::max(best, std::sqrt((std::pow(rms(r.L, a, a + 44100), 2) + std::pow(rms(r.R, a, a + 44100), 2)) / 2));
            lo = i ? std::min(lo, db(best)) : db(best); hi = std::max(hi, db(best)); top = std::max({top, peak(r.L), peak(r.R)});
        }
        check(hi - lo < 3.5 && top < 0.99, "32 patterns, loudest second: %.1f to %.1f dB", lo, hi);
        check(top < 0.99, "highest peak %.3f", top);
    }
    if (part(14)) tSwing();
    if (part(15)) tRolls();
    if (part(16)) tChange();
    if (part(17))       // processor and memory
    {
        double best = 1e9;
        for (int run = 0; run < 3; ++run)
        {
            Rig r; r.run_files = false; r.prog(0); for (int q = 0; q < kSounds; ++q) { r.knob(q, Fx, 1); r.knob(q, Pitch, q % 2 ? 17.0f : -11.0f); r.knob(q, Filter, 90); for (int i = 0; i < 16; ++i) r.steps(q, {i}); }
            r.put(p_fxtype, 0); r.put(p_ddep, 60); r.press(p_play); r.clear(); r.beats(1);
            const auto a = std::chrono::steady_clock::now(); r.run(20.0); best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count() / 20.0);
        }
        check(best < 0.05, "all ten parts, filter, Reverb and delay: %.2f %% of one PC core (best of 3)", best * 100);
        double pitchFx = 1e9;
        { Rig r; r.run_files = false; r.prog(0); for (int q = 0; q < kSounds; ++q) { r.knob(q, Fx, 1); r.knob(q, Pitch, 63); for (int i = 0; i < 16; ++i) r.steps(q, {i}); } r.put(p_fxtype, 4); r.put(p_edit1, 127); r.press(p_play); r.beats(1);
          const auto a = std::chrono::steady_clock::now(); r.run(20.0); pitchFx = std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count() / 20.0; }
        check(pitchFx < 0.08, "worst case, all two octaves up into Pitch Shft: %.2f %%", pitchFx * 100);
        { Rig r; size_t mem = 0; for (int i = 0; i < kSlots; ++i) if (const Sample* s = r.p->slots_.sample(i)) for (int c = 0; c < s->channels; ++c) for (auto& v : s->ch[c]) mem += v.capacity() * 4;
          mem += 2 * r.p->slots_.rec_[0].capacity() * 4 + 2 * r.p->kit_.echo.b[0].capacity() * 4;
          check(mem < 30e6, "a new project holds %.1f MB of sound and buffers; at the cap about %.1f MB", mem / 1e6, (kMemoryCap * 1.75 * 4 + 2 * 441000 * 4 + 2 * 262144 * 4) / 1e6); }
    }
    return fails;
}
