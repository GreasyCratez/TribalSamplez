// Tribal Samplez - a twelve-part sample drum machine with a step sequencer, for MPC standalones.
//
//   sequencer (64 steps a part) --+
//   pads, part keys, step keys ---+--> Voices.h: ten sample parts --> Effects.h --> delay --> (resample) --> metronome --> volume --> soft limit --> out
// Who does what:
//   Bank.h      64 patterns, now and as written; the song
//   Slots.h     32 sample slots, the file browser, loading and writing, on a thread of its own
//   Samples.h   one loaded sound          Voices.h   playing them          Effects.h   the eleven effects
//   this file   the clock, the sequencer, recording, resampling, every key of the panel, the display and the lamps
//   gc_padmap.h the PADS page: the player's own pads, a note-to-note map in front of MIDI notes mode "Pads"
//
// One rule keeps the threads apart: everything happens in process(). It compares every parameter with the value it saw last; a
// difference is a hand on the panel, a Q-Link or automation. A key is a press whenever its value changes. While the host's
// thread loads a project or a program (guard_ is odd) nothing is compared. What the engine changes itself goes back to the
// host through a small queue, a few values a block (setValue / tellHost).
//
// The panel has one set of knobs for all parts: the e_ parameters. They stand for the chosen part's own parameters: a hand on one
// moves the real one, and a change of the real one (or of the choice) moves the knob.
//
// SPDX-License-Identifier: MIT
#include "mpc_plugin.h"
#include "gc_preset_report.h"
#include "Bank.h"
#include "Voices.h"
#include "Slots.h"
#include "gc_padmap.h"
#include "mpc_resources.h"
#include <string>

using namespace ts;

namespace {
constexpr int kRollHits[kRolls] = {1, 2, 3, 4, 6, 8};
constexpr float kTimeLen[kTimes] = {0.25f, 1 / 3.0f, 0.5f, 2 / 3.0f, 0.75f, 1, 4 / 3.0f, 1.5f, 2, 2.5f, 3, 4, 5, 6, 7, 8};
constexpr int kLive = p_d1;                                                          // parameters from here on are lamps
constexpr int kDelayTrack = kParts, kFxTrack = kParts + 1, kTracks = kParts + 2;      // the delay's and the effect's motion run as two more tracks
constexpr int oSmp = p_p1_smp - p_p1_pitch, oMot = p_p1_mot - p_p1_pitch, oLen = p_p1_len - p_p1_pitch, oRoll = p_p1_roll - p_p1_pitch, oMute = p_p1_mute - p_p1_pitch;
static_assert(p_sl_mute - p_p1_pitch == kSounds * kPart - 1 && p_p1_fx - p_p1_pitch == kKnobs - 1 && p_e_fx - p_e_pitch == kKnobs - 1, "the parts must lie side by side");
constexpr int kClassic[kSounds] = {36, 38, 42, 46, 39, 41, 45, 37, 63, 49};          // the usual drum notes, part by part
enum LaneIndex { LLevel, LPitch, LRoll, LChance };
enum Mode { MPattern, MSong, MGlobal, MMidi };
enum Notes { NPads, NClassic, NChromatic, NPatterns, NMutes };
enum Extra { XNone, XSwing, XMove, XWrite };                                         // what the dial turns instead of the lit row
enum PadKey { KAccent = 10, KSolo, KRev, KFx, KRollKey, KMute };                  // the last six keys of Part Select
// the read-out's text: a parameter, a step, or one of these
enum Say { SPattern, SParam, SStep, SItem, SWords, SPart };
constexpr const char* kWords[] = {"", "Written", "Protected", "Copied", "Pasted", "Nothing to paste", "Motion cleared", "Part cleared", "Random part",
                                  "Undone", "Reloaded", "Write: dial, then WRITE", "Rest", "Nothing to undo", "Move the part: dial", "Step recording",
                                  "Realtime recording", "The song is empty", "Part keys mute", "Accent has only a Level", "Resample: waiting", "Resampling",
                                  "Resample done", "Resample: nothing heard", "Still saving, one moment"};
enum Word { WNone, WWritten, WProtected, WCopied, WPasted, WNoCopy, WNoMotion, WCleared, WRandom, WUndone, WReloaded, WWrite, WRest, WNoUndo, WMove, WStepRec,
            WLiveRec, WNoSong, WMuteKeys, WOnlyLevel, WArmed, WSampling, WSampled, WNothing, WBusy };
int kindOf(int p) { return p == Slice ? 1 : p < kSounds ? 0 : 2; }      // parts that can swap sounds
}  // namespace

class TribalSamplez : public mpc::Plugin
{
public:
    TribalSamplez() : mpc::Plugin(makeInfo())
    {
        declare(*this);
        bank_.init(*this);
        for (int i = 0; i < Count; ++i) { soundOf_[i] = -1; slow_[i] = (i >= p_p1_pitch && i < p_g1_1 + 16 * kParts); }
        for (int s = 0; s < kSoundCount; ++s) soundOf_[kSound[s]] = s;
        for (int i = 0; i < kFactoryCount; ++i)
        {
            std::vector<float> v;
            for (int q = 0; q < numParams(); ++q) v.push_back(param(q).def);
            for (int s = 0; s < kSoundCount; ++s) v[(size_t)kSound[s]] = param(kSound[s]).toPlain(bank_.now[i].sound[s].load());
            v[p_pattern] = (float)(i + 1);
            addProgram(kFactory[i].name, v);
        }
        for (int s = 0; s < kSoundCount; ++s) setNormalised(kSound[s], bank_.now[0].sound[s].load());
        int firstNote[kSounds];
        for (int s = 0; s < kSounds; ++s) firstNote[s] = kPadBase + s;
        const std::string dir = mpc::detail::computePluginFolder();                  // (not pluginFolder(): its static crashes at unload)
        pads_.start(dir, firstNote, kSounds);
        slots_.folder(dir);
        for (long& x : skip_) x = -1;
        for (int& x : at_) x = -1;
        for (int& x : count_) x = 16;
        for (double& x : flash_) x = -9;
        takeAll();
        for (int s = 0; s < kSounds; ++s) turn(p_pad0 + s, (float)padShown(s));
    }
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Tribal Samplez"; i.vendor = "GreasyCratez"; i.uniqueId = MPC_FOURCC('T', 'r', 'S', 'm');
        i.version = 1020; i.isInstrument = true; i.numInputs = 0; i.numOutputs = 2;                       // 0.1.2
        return i;
    }

    // ---- the host's thread ------------------------------------------------------------------------------------------------
    void prepare(double sr, int) override
    {
        sr_ = mpc::clamp(sr, 22050.0, 192000.0); kit_.size(sr_); slots_.sizeRecord(sr_); sampling_ = 0; fresh_.store(true);
        if (!waited_ && slots_.threaded()) { slots_.waitFirst(); waited_ = true; }
    }
    void reset() override { fresh_.store(true); }
    void startFiles() { slots_.start(); }
    void stopFiles() { slots_.stop(); }
    // saved: u32 length of the patterns, the patterns, the sample slots, the pads
    void saveExtraState(std::vector<uint8_t>& out) override
    {
        const size_t head = out.size(); out.insert(out.end(), 4, 0);
        bank_.save(*this, out);
        const uint32_t n = (uint32_t)(out.size() - head - 4);
        for (int i = 0; i < 4; ++i) out[head + (size_t)i] = (uint8_t)(n >> (8 * i));
        slots_.save(out);
        pads_.save(out);
    }
    void loadExtraState(const uint8_t* d, size_t n) override
    {
        n = pads_.load(d, n);
        if (n < 4) return;
        const size_t len = (size_t)d[0] | (size_t)d[1] << 8 | (size_t)d[2] << 16 | (size_t)d[3] << 24;
        if (len > n - 4) return;
        bank_.load(*this, d + 4, len);
        slots_.load(d + 4 + len, n - 4 - len);
    }
    void padsAsBuilt() { pads_.clear(); }                // before a project is loaded: its own pads, or those as built
    // Around effSetChunk and effSetProgram (see the entry at the end). A program is a pattern: it changes the pattern and its
    // sound, never the notes you made, the transport or the settings.
    void beginLoad() { guard_.fetch_add(1, std::memory_order_acq_rel); }
    void endLoad(int program)
    {
        if (program >= 0) picked_.store(program, std::memory_order_relaxed);
        else loaded_.store(true, std::memory_order_relaxed);
        guard_.fetch_add(1, std::memory_order_acq_rel);
    }
    void blankNow()                                     // tests: the pattern on the knobs has no steps and no motion
    {
        for (int q = 0; q < kParts; ++q) for (int i = 0; i < kSteps; ++i) pat().put(q, i, Step());
        for (int k = 0; k < kMoves; ++k) for (int i = 0; i < kSteps; ++i) pat().setMotion(k, i, 0);
        refresh_ = true;
    }
    void keepSettings() { kept_.resize((size_t)Count); for (int i = 0; i < Count; ++i) kept_[(size_t)i] = getNormalised(i); }
    void giveSettingsBack() { for (int i = 0; i < Count; ++i) if (soundOf_[i] < 0 && i != p_pattern) setNormalised(i, kept_[(size_t)i]); }

    bool formatValue(int i, float v, std::string& out) override
    {
        char b[64] = "";
        const int n = (int)std::lround(v);
        if (i == p_sbank) { out = slots_.bankText(n); return true; }
        if (i >= p_pad0 && i < p_pad0 + kSounds)
        {
            if (n >= gc::PadMap::kNone) out = "None";
            else
            {
                if (n >= kPadBase && n < kPadBase + 64) std::snprintf(b, sizeof b, "%c%02d", 'A' + (n - kPadBase) / 16, (n - kPadBase) % 16 + 1);
                else std::snprintf(b, sizeof b, "Note %d", n);
                out = b;
            }
            return true;
        }
        if (i == p_learn) return false;
        if (i == p_info) { readOut(b, sizeof b); out = b; return true; }
        if (i == p_wl || i == p_wl2)                                        // the sample's name in two lines
        {
            const std::string name = getInt(p_part) < kSounds ? slots_.name(getInt(prm(getInt(p_part), oSmp))) : std::string("-");
            size_t cut = name.size() <= 10 ? name.size() : name.rfind(' ', 10);
            if (cut == std::string::npos || cut == 0) cut = 10;
            out = i == p_wl ? name.substr(0, cut) : cut < name.size() ? name.substr(cut + (name[cut] == ' ' ? 1 : 0), 10) : "";
            return true;
        }
        if (i == p_fxn) { out = param(p_fxtype).choices[(size_t)mpc::clamp(getInt(p_fxtype), 0, (int)gcfx::kTypes - 1)]; return true; }
        if (i >= p_bl1 && i <= p_bl7) { out = slots_.text(i - p_bl1); return true; }
        if (i == p_bpath) { out = slots_.text(Slots::TPath); return true; }
        if (i == p_bstat) { out = slots_.text(Slots::TStatus); return true; }
        if (i == p_sname) { out = slots_.text(Slots::TSlot); return true; }
        if (i == p_sinfo) { out = slots_.text(Slots::TInfo); return true; }
        if (i == p_smem) { out = slots_.text(Slots::TMemory); return true; }
        if (i >= kLive) { out.clear(); return true; }
        if (i >= p_e_pitch && i <= p_e_mute)                               // a knob of the panel: what the chosen part makes of it
        {
            const int id = behind(getInt(p_part), i - p_e_pitch);
            if (id < 0) { out = "-"; return true; }
            const float w = param(id).toPlain(param(i).toNormalised(v));
            if (!formatValue(id, w, out)) out = param(id).display(w);
            return true;
        }
        if (i >= p_p1_pitch && i < p_ac_mute)
        {
            const int k = (i - p_p1_pitch) % kPart;
            switch (k)
            {
            case Pitch: { const float t = semisOf(v); std::snprintf(b, sizeof b, std::fabs(t) < 0.05f ? "0 st" : "%+.1f st", (double)t); break; }
            case Filter: if (n >= 127) std::snprintf(b, sizeof b, "Open"); else hertz(40.0f * std::pow(2.0f, 9.0f * (float)n / 127.0f), b, sizeof b); break;
            case Pan: if (n == 0) std::snprintf(b, sizeof b, "Center"); else std::snprintf(b, sizeof b, "%s %d", n < 0 ? "Left" : "Right", std::abs(n)); break;
            case Level: case Start: case End: std::snprintf(b, sizeof b, "%d", n); break;
            default:
                if (k == oSmp) { std::snprintf(b, sizeof b, "%02d %s", n + 1, slots_.name(n).c_str()); break; }
                return false;
            }
            out = b; return true;
        }
        if (i == p_pattern) { patternName(n - 1, b, sizeof b); out = b; return true; }
        if (i == p_tempo) { if (n <= 19) out = "MPC"; else { std::snprintf(b, sizeof b, "%d BPM", n); out = b; } return true; }
        if (i == p_dial) { itemText(itemNow_.load(), b, sizeof b); out = b; return true; }
        if (i == p_row) { itemName(item(getInt(p_mode), n - 1), b, sizeof b); out = b; return true; }
        if (i == p_chan) { if (n == 0) out = "All"; else { std::snprintf(b, sizeof b, "%d", n); out = b; } return true; }
        if (i == p_base) { std::snprintf(b, sizeof b, "Note %d", n); out = b; return true; }
        if (i == p_trans) { std::snprintf(b, sizeof b, n ? "%+d st" : "%d st", n); out = b; return true; }
        if (i == p_dtime)
        {
            const int t = timeIndex(v / 127.0f);
            if (getBool(p_dsync)) std::snprintf(b, sizeof b, "%s step%s", kTimeText[t], t == 5 ? "" : "s"); else seconds(delaySec(v / 127.0f), b, sizeof b);
            out = b; return true;
        }
        if (i >= p_sf1 && i < p_sf1 + 16) { songText(getInt(p_slane), fromSong(getInt(p_slane), v), b, sizeof b); out = b; return true; }
        if (i >= p_f1 && i < p_f1 + 16) { laneText(getInt(p_part), getInt(p_lane), v, b, sizeof b); out = b; return true; }
        if (kUnit[i][0])
        {
            out = param(i).display(v);
            if (kUnit[i][0] != '%') out += " ";
            out += kUnit[i];
            return true;
        }
        return false;
    }

    // ---- the audio thread ---------------------------------------------------------------------------------------------------
    void process(mpc::ProcessContext& c) override
    {
        if (fresh_.exchange(false)) { kit_.hush(); click_ = 0; for (int& r : rolls_) r = 0; sampleStop(); }
        slots_.take([this](const Sample* x) { return kit_.uses(x); }, [this](const Sample* x) { kit_.drop(x); });
        const unsigned g = guard_.load(std::memory_order_acquire);
        if (!(g & 1))
        {
            if (g != seen_) { seen_ = g; afterLoad(); }
            scan(g);
            pads(c.numFrames);
        }
        transport(c.transport, c.numFrames);
        float* L = c.outputs[0];
        float* R = c.numOutputs > 1 ? c.outputs[1] : nullptr;
        float l[kChunk], r[kChunk], most = 0;
        const float vol = v_[p_volume] * 0.01f, volTo = vol * vol * 1.5625f, volStep = 1 - std::exp(-1 / (0.01f * (float)sr_));
        int i = 0, m = 0;
        while (i < c.numFrames)
        {
            while (m < c.numMidiEvents && c.midi[m].sampleOffset <= i) midi(c.midi[m++]);
            int n = std::min(kChunk, c.numFrames - i);
            if (m < c.numMidiEvents) n = std::min(n, c.midi[m].sampleOffset - i);
            if (run_) n = std::max(1, std::min(n, untilEvent(n)));
            else if (rolling(part_)) { if (rollLeft_ <= 0) { handPiece(part_); fire(part_, gainOf(100) * lift(), playOfs_); rollLeft_ += (long)(0.5 * stepBeats_ * 60 / bpm_ * sr_); } n = (int)std::min<long>(n, std::max(1L, rollLeft_)); rollLeft_ -= n; }
            else rollLeft_ = 0;
            Tone q[kSounds]; Mix x;
            tone(q, x);
            kit_.run(l, r, n, q, x);
            sampleRun(l, r, n);
            for (int k = 0; k < n; ++k)
            {
                volNow_ += (volTo - volNow_) * volStep;
                float a = l[k], b = r[k];
                if (click_ > 0) { const float s = 0.35f * std::sin(6.2831853f * clickPh_) * click_; clickPh_ += clickHz_ / (float)sr_; if (clickPh_ >= 1) clickPh_ -= 1; click_ -= 1 / (0.03f * (float)sr_); a += s; b += s; }
                a = roof(a * volNow_); b = roof(b * volNow_);
                if (!(std::fabs(a) < 8) || !(std::fabs(b) < 8)) { a = b = 0; kit_.hush(); }
                most = std::max(most, std::max(std::fabs(a), std::fabs(b)));
                L[i + k] = a; if (R) R[i + k] = b;
            }
            if (run_) { pos_ += inc_ * n; due(); beatClick(); }
            i += n;
        }
        if (most > 0.97f) peakLeft_ = 0.18f;
        const float dt = (float)(c.numFrames / sr_);
        peakLeft_ -= dt; sayLeft_ -= dt; clock_ += dt; tickLeft_ -= dt; quiet_ -= dt;
        if (settle_ && quiet_ <= 0)                      // a project never opens running: its PLAY, REC and Shift keys go up once the host may be told
        {
            settle_ = false;
            if (!run_) setValue(p_play, 0);
            for (int k : {p_rec, p_shift, p_roll}) setValue(k, 0);
        }
        if (tickLeft_ <= 0) { tickLeft_ = 0.012f; panel(); }
        tellHost(dt);
    }

private:
    // ---- plain numbers from knobs -------------------------------------------------------------------------------------------
    static float delaySec(float x) { return 0.005f * std::pow(400.0f, x); }                   // 5 ms to 2 s
    static int timeIndex(float x) { return mpc::clamp((int)std::lround(x * (kTimes - 1)), 0, kTimes - 1); }
    static float roof(float x) { const float a = std::fabs(x); return a < 0.7f ? x : std::copysign(0.7f + 0.28f * gcfx::soft((a - 0.7f) / 0.28f), x); }
    static void seconds(float s, char* b, size_t n) { if (s < 0.0995f) std::snprintf(b, n, "%.1f ms", (double)s * 1000); else if (s < 0.9995f) std::snprintf(b, n, "%.0f ms", (double)s * 1000); else std::snprintf(b, n, "%.1f s", (double)s); }
    static void hertz(float h, char* b, size_t n) { if (h < 10) std::snprintf(b, n, "%.2f Hz", (double)h); else if (h < 1000) std::snprintf(b, n, "%.0f Hz", (double)h); else std::snprintf(b, n, "%.1f kHz", (double)h * 0.001); }
    static float gainOf(int level) { return std::pow((float)level * 0.01f, 1.5f); }           // a step's level: 100 = as the knob says

    // ---- where a part's parameters are --------------------------------------------------------------------------------------
    static int prm(int part, int o) { return p_p1_pitch + part * kPart + o; }
    static int lenOf(int part) { return part == kAccent ? (int)p_acclen : prm(part, oLen); }
    static int muteOf(int part) { return part == kAccent ? (int)p_ac_mute : prm(part, oMute); }
    static int behind(int part, int k)                                  // what a knob of the panel stands for; -1 = nothing
    {
        if (k == p_e_len - p_e_pitch) return lenOf(part);
        if (k == p_e_mute - p_e_pitch) return muteOf(part);
        if (part == kAccent) return k == Level ? (int)p_acc : -1;
        return prm(part, k);
    }

    // ---- parameters: what a hand changed, and what the engine changes itself ------------------------------------------------
    int iv(int i) const { return (int)std::lround(v_[i]); }
    bool bv(int i) const { return v_[i] >= 0.5f; }
    void takeAll() { for (int i = 0; i < Count; ++i) { norm_[i] = getNormalised(i); v_[i] = param(i).toPlain(norm_[i]); } part_ = mpc::clamp(iv(p_part), 0, kParts - 1); }
    void setNorm(int i, float n)
    {
        n = mpc::clamp(n, 0.0f, 1.0f);
        if (n == norm_[i]) return;
        setNormalised(i, n);
        norm_[i] = n; v_[i] = param(i).toPlain(n);
        if (!dirty_[i]) { dirty_[i] = true; ++dirtyCount_[slow_[i]]; }
    }
    void setValue(int i, float plain) { setNorm(i, param(i).toNormalised(plain)); }
    void tellHost(float dt)                              // at most 400 a second, 8 a block, silent for 2 s after a load; what shows first, first
    {
        budget_ = std::min(96.0f, budget_ + 400 * dt);
        if (quiet_ > 0) return;
        int sent = 0;
        for (int lane = 0; lane < 2; ++lane)
            for (int seen = 0; seen < Count && sent < 8 && dirtyCount_[lane] > 0 && budget_ >= 1; ++seen)
            {
                int& t = tell_[lane]; t = t + 1 < Count ? t + 1 : 0;
                if (!dirty_[t] || slow_[t] != (lane == 1)) continue;
                dirty_[t] = false; --dirtyCount_[lane]; ++sent; budget_ -= 1;
                notifyHostParameterChanged(t);
            }
    }
    void scan(unsigned g)
    {
        int n = 0;
        for (int i = 0; i < kLive; ++i) { const float x = getNormalised(i); if (x != norm_[i]) { moved_[n] = i; seenAt_[n++] = x; } }
        if (n == 0 || guard_.load(std::memory_order_acquire) != g) return;           // a load began in the middle: these are not hands
        for (int k = 0; k < n; ++k)
        {
            const int i = moved_[k];
            norm_[i] = seenAt_[k]; v_[i] = param(i).toPlain(seenAt_[k]);
            changed(i);
        }
    }
    void afterLoad()
    {
        const int program = picked_.exchange(-1);
        if (loaded_.exchange(false))
        {
            takeAll();
            halt(true); sampleStop();
            bankKey_ = ~0u;
            cur_ = iv(p_pattern) - 1; queued_ = -1; extra_ = XNone; copied_ = undoOf_ = -1; quiet_ = 2; settle_ = true;
        }
        if (program >= 0)
        {
            takeAll();
            take(cur_);                                 // the old pattern plays on to its end if the sequencer runs
            choose(program);
        }
        refresh_ = dialStale_ = true;
        tickLeft_ = program >= 0 ? 0 : 0.05f;           // faders and lamps follow in this very block, before the knobs are reported to the MPC
        relen();
    }

    // ---- patterns -----------------------------------------------------------------------------------------------------------
    Pattern& pat() { return bank_.now[cur_]; }
    float soundOf(int pattern, int id) const { return param(id).toPlain(bank_.now[pattern].sound[soundOf_[id]].load(std::memory_order_relaxed)); }
    static double stepBeats(int scale) { return scale == 0 ? 0.25 : scale == 1 ? 0.125 : scale == 2 ? 1.0 / 3 : 1.0 / 6; }
    static int perBar(int scale) { return scale >= 2 ? 12 : 16; }
    static int playedSteps(int len, int scale) { const int bars = (len + 15) / 16, spb = perBar(scale); return (bars - 1) * spb + std::min(spb, len - 16 * (bars - 1)); }
    int stepAt(long n, int p) const { const int k = (int)(((n % count_[p]) + count_[p]) % count_[p]); return (k / spb_) * 16 + k % spb_; }
    void relen()
    {
        scale_ = iv(p_scale); spb_ = perBar(scale_);
        int longest = 1;
        for (int p = 0; p < kParts; ++p) { count_[p] = playedSteps(iv(lenOf(p)), scale_); longest = std::max(longest, count_[p]); }
        count_[kDelayTrack] = count_[kFxTrack] = longest;
        if (longest != longest_) { longest_ = longest; bound_ = (std::floor(std::max(0.0, pos_) / longest_) + 1) * longest_; }
        stepBeats_ = stepBeats(scale_);
        inc_ = bpm_ / 60 / sr_ / stepBeats_;
    }
    void take(int i)                                    // the pattern's sound goes to the knobs
    {
        cur_ = i;
        for (int s = 0; s < kSoundCount; ++s) setNorm(kSound[s], bank_.now[i].sound[s].load(std::memory_order_relaxed));
        touched_ = -1; refresh_ = dialStale_ = true;
        for (int& x : hot_) x = 0;
        for (int& x : held_) x = 0;
        relen();
    }
    void choose(int i)                                  // from a key, the dial, a program: at once, or at the end of the pattern
    {
        i = mpc::clamp(i, 0, kPatterns - 1);
        setValue(p_pattern, (float)(i + 1)); setValue(p_bank, (float)(i / 16 + 1));
        if (run_ && pos_ > 0.01 && i != cur_) { queued_ = i; }
        else if (i != cur_ || !run_) { queued_ = -1; take(i); if (run_) again(); }
        else queued_ = -1;
        say(SPattern, 0); dialStale_ = true;
    }
    void keepSound(int i) { pat().sound[soundOf_[i]].store(norm_[i], std::memory_order_relaxed); }
    void setSound(int i, float plain) { setValue(i, plain); keepSound(i); }
    void keepUndo() { undo_.copy(pat()); undoOf_ = cur_; }
    bool locked() { if (!bv(p_protect)) return false; words(WProtected); return true; }

    // ---- the clock ----------------------------------------------------------------------------------------------------------
    double swingAt(long n) const { return (n & 1) ? (v_[p_swing] - 50) * 0.02 : 0; }
    double timeOf(long n) const { return (double)n + swingAt(n); }
    void transport(const mpc::Transport& t, int frames)
    {
        const bool host = t.valid && t.playing, own = iv(p_tempo) > 19, withHost = iv(p_start) == 0;
        const double bpm = own ? v_[p_tempo] : mpc::clamp(t.tempoValid && t.bpm > 1 ? t.bpm : 120.0, 20.0, 300.0);
        bpm_ = bpm; inc_ = bpm_ / 60 / sr_ / stepBeats_;
        if (host != host_)
        {
            host_ = host; follows_ = false;
            if (withHost)
            {
                if (host) { setValue(p_play, 1); start(true); }
                else if (run_) { setValue(p_play, 0); halt(false); }
            }
        }
        const bool lock = run_ && host && !own && t.ppqValid && std::fabs(t.ppqPos) < 1e8;
        if (!lock) { follows_ = false; if (run_ && line_) lineUp(); return; }
        const double want = (t.ppqPos - anchor_) / stepBeats_;
        if (!follows_ || std::fabs(want - pos_) > 0.25 + 2 * inc_ * frames) { follows_ = true; seek(t.ppqPos); }
        else pos_ = want;
    }
    // Finds the place of a song position: in the song, or in a pattern that began at 0
    void seek(double ppq)
    {
        anchor_ = 0; rep_ = 0;
        if (bv(p_song) && songReady())
        {
            double all = 0;
            const int slots = songSlots();
            for (int i = 0; i < slots; ++i) all += slotBeats(i);
            double at = ppq > 0 && all > 0 ? std::fmod(ppq, all) : 0, base = ppq - at;
            if (ppq < 0) base = 0;
            for (int i = 0; i < slots; ++i)
            {
                const double one = slotBeats(i) / bank_.song[i].repeats.load();
                for (int k = 0; k < bank_.song[i].repeats.load(); ++k)
                {
                    if (at < one - 1e-7) { slot_ = i; rep_ = k; anchor_ = base; goto found; }
                    at -= one; base += one;
                }
            }
            slot_ = 0; anchor_ = ppq;
        found:
            sing();
        }
        else if (queued_ >= 0) { const int q = queued_; queued_ = -1; take(q); }
        pos_ = (ppq - anchor_) / stepBeats_;
        lineUp();
    }
    void lineUp()                                       // after a jump: which steps come next
    {
        line_ = false;
        for (int p = 0; p < kTracks; ++p)
        {
            next_[p] = (long)std::floor(std::max(0.0, pos_));
            while (timeOf(next_[p]) < pos_ - 1e-6) ++next_[p];
            rolls_[p] = 0; skip_[p] = -1;
        }
        bound_ = (std::floor(std::max(0.0, pos_) / longest_ + 1e-9) + 1) * longest_;
        beat_ = (long)std::ceil(beats() - 1e-6) - 1;
        due();
    }
    double beats() const { return anchor_ + pos_ * stepBeats_; }
    void start(bool top)
    {
        run_ = true;
        if (top) { pos_ = 0; anchor_ = 0; }
        if (pos_ <= 0 && bv(p_song) && songReady()) { slot_ = top ? 0 : songFrom(); rep_ = 0; sing(); }
        if (sampling_ == 1 && pos_ <= 0) sampleBegin();
        follows_ = false; line_ = true;                  // transport() lines it up with the MPC, or from where it stands
        relen();
        if (bv(p_rec)) words(WLiveRec);
    }
    void again() { anchor_ += pos_ * stepBeats_; pos_ = 0; lineUp(); }      // step 1, now
    void halt(bool top)
    {
        run_ = false; follows_ = false; restart_ = false;
        kit_.stopAll(); sampleStop();                     // Stop ends everything: voices, effect and delay
        for (int p = 0; p < kTracks; ++p) rolls_[p] = 0;
        for (int& h : hot_) h = 0;
        if (top) { pos_ = 0; anchor_ = 0; bound_ = longest_; for (int p = 0; p < kTracks; ++p) { next_[p] = 0; at_[p] = -1; } }
        if (queued_ >= 0) { const int q = queued_; queued_ = -1; take(q); }
    }
    int untilEvent(int n) const
    {
        double t = bound_;
        for (int p = 0; p < kTracks; ++p) { t = std::min(t, timeOf(next_[p])); if (rolls_[p] > 0) t = std::min(t, rollAt_[p]); }
        const double s = (t - pos_) / inc_;
        return s >= n ? n : std::max(1, (int)std::ceil(s - 1e-6));
    }
    void due()                                          // everything whose time has come, in order
    {
        const double now = pos_ + 1e-7;
        for (int guard = 0; guard < 64; ++guard)
        {
            bool any = false;
            if (bound_ <= now) { turn(); return due(); }
            for (int p = 0; p < kTracks; ++p)
            {
                if (rolls_[p] > 0 && rollAt_[p] <= now) { --rolls_[p]; rollAt_[p] += rollGap_[p]; if (audible(p)) { piece_ = rollPiece_[p]; fire(p, rollGain_[p], rollOfs_[p]); } any = true; }
                if (timeOf(next_[p]) <= now)
                {
                    if (restart_) { restart_ = false; const double n = (double)next_[p]; anchor_ += n * stepBeats_; pos_ -= n; for (long& x : next_) x = 0; bound_ = longest_; return due(); }
                    step(p, next_[p]++); any = true;
                }
            }
            if (!any) return;
        }
    }
    void turn()                                         // the end of a pattern
    {
        if (sampling_ == 2 && sampleRuns_) sampleStop(); else if (sampling_ == 1) sampleBegin();        // one pass of the pattern
        int go = -1;
        if (bv(p_song) && songReady())
        {
            if (++rep_ >= bank_.song[slot_].repeats.load()) { rep_ = 0; slot_ = (slot_ + 1) % kSong; if (slot_ >= songSlots()) slot_ = 0; go = bank_.song[slot_].pattern.load() - 1; }
        }
        else { go = queued_; queued_ = -1; }
        if (go < 0) { bound_ += longest_; return; }
        const double end = bound_;
        anchor_ += end * stepBeats_; pos_ -= end;
        for (int p = 0; p < kTracks; ++p) { next_[p] = 0; rolls_[p] = 0; }
        const double was = stepBeats_;
        if (bv(p_song)) sing(); else { take(go); setValue(p_pattern, (float)(go + 1)); }
        pos_ *= was / stepBeats_;
        bound_ = longest_;
    }
    void beatClick()
    {
        const long b = (long)std::floor(beats() + 1e-7);
        if (b == beat_) return;
        beat_ = b; beatAge_ = clock_;
        const int m = iv(p_metro);
        if (m == 2 || (m == 1 && bv(p_rec))) { click_ = 1; clickPh_ = 0; clickHz_ = b % 4 == 0 ? 1760.0f : 1175.0f; }
    }

    // ---- the song -----------------------------------------------------------------------------------------------------------
    int songSlots() const { int n = 0; while (n < kSong && bank_.song[n].pattern.load(std::memory_order_relaxed) > 0) ++n; return n; }
    bool songReady() const { return bank_.song[0].pattern.load(std::memory_order_relaxed) > 0; }
    int songFrom() const { const int s = iv(p_songpos) - 1; return s < songSlots() ? s : 0; }
    double slotBeats(int i) const
    {
        const int q = bank_.song[i].pattern.load() - 1, sc = (int)std::lround(soundOf(q, p_scale));
        int most = 1;
        for (int p = 0; p < kParts; ++p) most = std::max(most, playedSteps((int)std::lround(soundOf(q, lenOf(p))), sc));
        return bank_.song[i].repeats.load() * stepBeats(sc) * most;
    }
    void sing()                                         // the slot's pattern and tuning
    {
        const int q = bank_.song[slot_].pattern.load() - 1;
        if (q >= 0 && q != cur_) take(q);
        setValue(p_pattern, (float)(cur_ + 1));
        songOfs_ = bank_.song[slot_].ofs.load();
    }

    // ---- the sequencer ------------------------------------------------------------------------------------------------------
    bool rolling(int p) const { return p < kSounds && p == part_ && (bv(p_roll) || rollHeld_); }
    bool audible(int p) const
    {
        if (bv(muteOf(p))) return false;
        return !bv(p_solo) || part_ == kAccent || p == part_;
    }
    void step(int p, long n)
    {
        const int i = stepAt(n, p);
        at_[p] = i;
        const int first = p < kSounds ? p * kKnobs : p == kFxTrack ? kFxMoves : kDelayMoves, lanes = p < kSounds ? kKnobs : p >= kDelayTrack ? 2 : 0;
        if (bv(p_rec))                                  // a knob moved while recording: its place, on every step for one round
            for (int k = first; k < first + lanes; ++k) if (hot_[k] > 0) { --hot_[k]; pat().setMotion(k, i, 1 + (int)std::lround(norm_[laneParam(k)] * 127)); refresh_ = true; }
        if (p >= kDelayTrack) return;
        const Step s = pat().get(p, i);
        if (p == kAccent) { if (s.on && !bv(p_ac_mute)) flash_[p] = clock_; return; }
        const bool roll = rolling(p);
        if (!s.on && !roll) return;
        for (int k = first; k < first + lanes; ++k) held_[k] = pat().motion(k, i);
        if (n == skip_[p]) { skip_[p] = -1; return; }   // it was just played by hand
        if (!roll && s.chance < 10 && rng_.uni() * 10 >= (float)s.chance) return;
        if (!audible(p)) return;
        const float gain = gainOf(s.on ? s.level : 90) * accentAt(n);
        const int hits = std::max({kRollHits[s.roll], bv(prm(p, oRoll)) ? 2 + iv(p_rtype) : 1, roll ? 2 : 1});
        piece_ = (int)(((n % count_[p]) + count_[p]) % count_[p]);      // a slice part plays the piece of this step
        fire(p, gain, s.pitch);
        rolls_[p] = 0;
        const double span = std::min(timeOf(n + 1), (double)bound_) - timeOf(n);      // the step as it really lasts: swung, or cut off by the pattern's end
        if (hits > 1) { rollGap_[p] = span / hits; rolls_[p] = hits - 1; rollAt_[p] = timeOf(n) + rollGap_[p]; rollGain_[p] = gain; rollOfs_[p] = s.pitch; rollPiece_[p] = piece_; }
    }
    float lift() const { return 1 + v_[p_acc] * (1.1f / 127.0f); }
    float accentAt(long n)                              // what the Accent part adds to everything on this step
    {
        if (bv(p_ac_mute)) return 1;
        const Step a = pat().get(kAccent, stepAt(n, kAccent));
        if (!a.on) return 1;
        if (a.chance < 10) { if (n != diceOf_) { diceOf_ = n; dice_ = rng_.uni() * 10; } if (dice_ >= (float)a.chance) return 1; }
        return 1 + v_[p_acc] * (1.1f / 127.0f) * (float)a.level * (1 / 127.0f);
    }
    void fire(int p, float gain, int ofs)
    {
        if (p >= kSounds) return;
        static const int cuts[kSounds] = {-1, -1, -1, -1, -1, P6B, P6A, P7B, P7A, -1};      // 6A and 6B share a voice, and so do 7A and 7B
        if (cuts[p] >= 0) kit_.choke(cuts[p]);
        flash_[p] = clock_;
        const Sample* smp = slots_.sample(iv(prm(p, oSmp)));
        if (!smp) return;
        const int motion = iv(prm(p, oMot));
        const double frames = smp->frames;
        double from = frames * moving(p * kKnobs + Start, p, motion), to = frames * moving(p * kKnobs + End, p, motion);
        to = std::max(to, from + 0.01 * smp->rate);
        const bool rev = moving(p * kKnobs + Rev, p, motion) >= 0.5f;
        if (p == Slice)
        {
            const int count = iv(p_slices), k = ((piece_ % count) + count) % count, sens = iv(p_sens);
            const double a = sliceAt(*smp, from, to, count, sens, k), b = sliceAt(*smp, from, to, count, sens, k + 1);
            kit_.strike(p, smp, a, b, rev, gain, (float)ofs, true);
        }
        else kit_.strike(p, smp, from, to, rev, gain, (float)ofs, false);
    }

    // ---- played by hand -----------------------------------------------------------------------------------------------------
    // ---- the player's own pads (the PADS page) ------------------------------------------------------------------------------
    // The map is kept in the places of the built-in First Pad (36), so it follows First Pad when that is moved.
    void turn(int i, float plain)                        // a PADS parameter: the screen may have written it, so compare with what is there
    {
        norm_[i] = getNormalised(i); v_[i] = param(i).toPlain(norm_[i]);
        setValue(i, plain);
    }
    int padShown(int sound) const
    {
        const int at = pads_.padOf(sound);
        if (at >= gc::PadMap::kNone) return gc::PadMap::kNone;
        const int n = at - kPadBase + getInt(p_base);
        return n >= 0 && n < 128 ? n : gc::PadMap::kNone;
    }
    void stopLearning() { turn(p_learn, 0); learnFor_ = 0; }
    void pads(int frames)
    {
        if (getInt(p_learn) > kSounds) { pads_.reset(); accHeld_ = rollHeld_ = false; stopLearning(); }        // Reset All
        const int learn = getInt(p_learn);
        if (learn != learnFor_) { learnFor_ = learn; learnLeft_ = (long)(10 * sr_); }
        else if (learnFor_ > 0 && (learnLeft_ -= frames) <= 0) stopLearning();          // forgotten: the next hit is just a hit
        for (int s = 0; s < kSounds; ++s) { const int n = padShown(s); if (getInt(p_pad0 + s) != n) turn(p_pad0 + s, (float)n); }
    }
    // The note to handle for an incoming one, in MIDI Notes "Pads" only; the other modes' notes are keys and commands.
    int padNote(int note, bool on)
    {
        const int base = iv(p_base), at = note - base + kPadBase;
        if (at < 0 || at > 127) return note;
        const int learn = getInt(p_learn);
        if (on && learn >= 1 && learn <= kSounds)
        {
            pads_.learn(learn - 1, at);
            accHeld_ = rollHeld_ = false;                // a held pad may have changed what it is
            stopLearning();
        }
        return pads_.translate(at) - kPadBase + base;
    }

    void midi(const mpc::MidiEvent& e)
    {
        const int ch = e.data[0] & 15, mode = iv(p_notes), only = iv(p_chan);
        if (only > 0 && ch != only - 1) return;
        if (e.isController() && e.isAllNotesOff()) { accHeld_ = rollHeld_ = false; setValue(p_play, 0); halt(true); return; }
        const bool on = e.isNoteOn();
        if (!on && !e.isNoteOff()) return;
        const int n = mode == NPads ? padNote(e.note(), on) : e.note(), k = n - iv(p_base);
        if (!on) { if (k == KAccent) accHeld_ = false; if (k == KMute) rollHeld_ = false; return; }
        const float a = v_[p_velo] * 0.01f;
        const int level = mpc::clamp((int)std::lround(100 * (1 - a) + a * (float)e.velocity()), 1, 127);
        switch (mode)
        {
        case NPads:
            if (k >= 0 && k < kSounds) hand(k, level, 0);
            else if (k == KAccent) accHeld_ = true;                     // hold it: everything you hit is accented
            else if (k == KMute) rollHeld_ = true;                      // hold it: the chosen part rolls
            else if (k > KAccent && k < KMute) partKey(k);
            else if (k > KMute && part_ < kSounds) hand(part_, level, mpc::clamp(n - 60, -48, 48));      // the keys above the pads: the chosen part, in tune
            break;
        case NClassic: for (int p = 0; p < kSounds; ++p) if (kClassic[p] == n) hand(p, level, 0); break;
        case NChromatic:
            if (part_ == Slice) { if (k >= 0) { piece_ = k; hand(part_, level, 0, false); } }             // the slice part: a key a piece
            else if (part_ < kSounds) hand(part_, level, mpc::clamp(n - 60, -48, 48));
            break;
        case NPatterns: if (k >= 0 && k < kPatterns) choose(k); break;
        case NMutes: if (k >= 0 && k < kParts) toggleMute(k); break;
        default: break;
        }
    }
    // the piece a hand plays on the slice part: the running step's, else the next one
    void handPiece(int p) { if (p == Slice) piece_ = run_ && at_[p] >= 0 ? (int)(((next_[p] - 1) % count_[p] + count_[p]) % count_[p]) : hands_++; }
    void hand(int p, int level, int ofs, bool next = true)
    {
        if (iv(p_knobs) == 0) pick(p);
        if (next) handPiece(p);
        playOfs_ = ofs;
        record(p, level, ofs);
        fire(p, gainOf(level) * (accHeld_ ? lift() : 1), ofs);
    }
    void pick(int p) { if (p != part_) { part_ = p; setValue(p_part, (float)p); refresh_ = dialStale_ = true; } }
    void toggleMute(int p) { const int m = muteOf(p); setValue(m, bv(m) ? 0.0f : 1.0f); if (bv(m) && p < kSounds) kit_.choke(p); refresh_ = true; say(SParam, m); }
    void record(int p, int level, int ofs)
    {
        if (!bv(p_rec)) return;
        Step s; s.on = true; s.level = level; s.pitch = mpc::clamp(ofs, -kTune, kTune);
        if (run_)
        {
            const long k = std::max(0L, (long)std::floor(pos_ + 0.5));
            pat().put(p, stepAt(k, p), s);
            if (k >= next_[p]) skip_[p] = k;
            if (accHeld_ && p != kAccent) { Step a; a.on = true; a.level = 127; pat().put(kAccent, stepAt(k, kAccent), a); }
        }
        else
        {
            sel_ = wrap(p, cursor_);
            pat().put(p, sel_, s); say(SStep, 0); advance(p);
        }
        refresh_ = true;
    }
    int wrap(int p, int i) const { const int len = iv(lenOf(p)); return ((i % len) + len) % len; }
    void advance(int p)
    {
        cursor_ = wrap(p, cursor_ + 1);
        while (cursor_ % 16 >= spb_) cursor_ = wrap(p, cursor_ + 1);          // twelve steps to a bar in triplets
        setValue(p_view, (float)(cursor_ / 16 + 1));
    }
    bool stepRec() const { return bv(p_rec) && !run_; }

    // ---- the sound, for the next few samples ----------------------------------------------------------------------------------
    static int laneParam(int lane) { return lane < kDelayMoves ? prm(lane / kKnobs, lane % kKnobs) : lane < kFxMoves ? (int)p_ddep + lane - kDelayMoves : (int)p_edit1 + lane - kFxMoves; }
    float moving(int lane, int p, int motion)           // where a knob is now, its motion included
    {
        const float own = norm_[laneParam(lane)]; const int here = at_[p];
        if (motion == 0 || !run_ || here < 0 || hot_[lane] > 0) return own;
        if (motion == 2) return held_[lane] ? (float)(held_[lane] - 1) * (1 / 127.0f) : own;
        const int a = pat().motion(lane, here);
        if (!a) return own;
        const bool isSwitch = lane < kDelayMoves && (lane % kKnobs == Rev || lane % kKnobs == Fx);
        int b = pat().motion(lane, stepAt(next_[p], p)); if (!b || isSwitch) b = a;
        const float f = lim((float)(pos_ - (double)(next_[p] - 1)), 0, 1);
        return ((float)a - 1 + (float)(b - a) * f) * (1 / 127.0f);
    }
    void tone(Tone* q, Mix& x)
    {
        const float tune = v_[p_trans] + (bv(p_song) ? (float)songOfs_ : 0.0f);
        for (int p = 0; p < kSounds; ++p)
        {
            const int motion = iv(prm(p, oMot));
            auto at = [&](int k) { return moving(p * kKnobs + k, p, motion); };
            q[p].semis = semisOf(at(Pitch) * 127 - 64) + tune;
            q[p].filter = at(Filter); q[p].level = at(Level);
            q[p].pan = lim((at(Pan) * 127 - 64) * (1 / 63.0f), -1, 1);
            q[p].fx = at(Fx) >= 0.5f;
        }
        const float stepSec = (float)(stepBeats_ * 60 / bpm_);
        x.fxType = iv(p_fxtype);
        x.e1 = moving(kFxMoves, kFxTrack, bv(p_fxmot) ? 1 : 0); x.e2 = moving(kFxMoves + 1, kFxTrack, bv(p_fxmot) ? 1 : 0);
        x.depth = moving(kDelayMoves, kDelayTrack, bv(p_dmot) ? 1 : 0);
        const float time = moving(kDelayMoves + 1, kDelayTrack, bv(p_dmot) ? 1 : 0);
        x.glide = !bv(p_dsync);
        x.delay = (float)sr_ * (bv(p_dsync) ? kTimeLen[timeIndex(time)] * stepSec : delaySec(time));
    }

    // ---- resampling: the plugin records its own output, before the volume knob ------------------------------------------------
    void resampleKey()
    {
        if (sampling_) { sampleStop(); return; }
        if (slots_.recordState() != 0) return words(WBusy);
        sampling_ = 1; sampleSlot_ = part_ < kSounds ? iv(prm(part_, oSmp)) : 0; sampleRuns_ = run_;
        words(WArmed);                                  // running: from the next step 1; standing: from the first sound
    }
    void sampleBegin() { slots_.recordStart(); sampling_ = 2; sampleRuns_ = run_; silent_ = 0; words(WSampling); }
    void sampleStop()
    {
        if (sampling_ == 2) { slots_.recordDone(sampleSlot_); words(WSampled); }
        else if (sampling_ == 1) words(WNothing);
        sampling_ = 0;
    }
    void sampleRun(const float* l, const float* r, int n)
    {
        if (!sampling_) return;
        int i = 0;
        if (sampling_ == 1)
        {
            if (run_) return;
            while (i < n && std::fabs(l[i]) < 1e-5f && std::fabs(r[i]) < 1e-5f) ++i;
            if (i == n) return;
            sampleBegin();
        }
        for (; i < n; ++i)
        {
            if (!slots_.record(l[i], r[i])) return sampleStop();
            silent_ = std::fabs(l[i]) < 1e-5f && std::fabs(r[i]) < 1e-5f ? silent_ + 1 : 0;
        }
        if (!sampleRuns_ && silent_ > (long)(1.5 * sr_)) sampleStop();
    }

    // ---- hands on the panel ---------------------------------------------------------------------------------------------------
    void changed(int i)
    {
        if (soundOf_[i] >= 0)
        {
            keepSound(i);
            if (i == p_scale || i == p_acclen || (i >= p_p1_pitch && i < p_ac_mute && (i - p_p1_pitch) % kPart == oLen))
            { relen(); if (i == p_scale && run_) { follows_ = false; if (!host_) lineUp(); } refresh_ = true; }
            touched_ = i;
            for (int k = 0; k <= p_e_mute - p_e_pitch; ++k) if (behind(part_, k) == i) setNorm(p_e_pitch + k, norm_[i]);
            int lane = -1, p = 0, sw = -1;              // the knob's motion lane, its track, and what switches its motion on
            if (i == p_ddep || i == p_dtime) { lane = kDelayMoves + i - p_ddep; p = kDelayTrack; sw = p_dmot; }
            else if (i == p_edit1 || i == p_edit2) { lane = kFxMoves + i - p_edit1; p = kFxTrack; sw = p_fxmot; }
            else if (i >= p_p1_pitch && i < p_ac_mute && (i - p_p1_pitch) % kPart < kKnobs) { p = (i - p_p1_pitch) / kPart; lane = p * kKnobs + (i - p_p1_pitch) % kPart; sw = prm(p, oMot); }
            if (lane >= 0 && bv(p_rec) && run_)
            {
                if (hot_[lane] == 0) hot_[lane] = count_[p];
                if (iv(sw) != 1 && !(p < kSounds && iv(sw) == 2)) setSound(sw, 1);
            }
            say(SParam, i);
            dialStale_ = true;
            return;
        }
        if (i >= p_e_pitch && i <= p_e_mute)            // a knob of the panel: the chosen part's own one moves
        {
            const int id = behind(part_, i - p_e_pitch);
            if (id < 0) return words(WOnlyLevel);
            if (i == p_e_mute) return toggleMute(part_);
            setNorm(id, norm_[i]);
            return changed(id);
        }
        if (i >= p_g1_1 && i < p_g1_1 + 16 * kParts)
        {
            const int p = (i - p_g1_1) / 16, k = (iv(p_view) - 1) * 16 + (i - p_g1_1) % 16;
            Step s = pat().get(p, k); s.on = bv(i); if (p == kAccent && s.on && s.level == 100) s.level = 127; pat().put(p, k, s);
            pick(p); sel_ = k; refresh_ = true;
            return say(SStep, 0);
        }
        if (i >= p_sf1 && i < p_sf1 + 16) return songFader(i - p_sf1);
        if (i >= p_sk1 && i < p_sk1 + 16) { setValue(p_songpos, (float)((iv(p_sview) - 1) * 16 + i - p_sk1 + 1)); if (iv(p_mode) != MSong) setValue(p_mode, MSong); extra_ = XNone; dialStale_ = true; return say(SItem, 0); }
        if (i >= p_st1 && i < p_st1 + 16) return stepKey(i - p_st1);
        if (i >= p_f1 && i < p_f1 + 16) return fader(i - p_f1);
        if (i >= p_pk1 && i < p_pk1 + 16) return partKey(i - p_pk1);
        for (int p = 0; p < kParts; ++p) if (i == muteOf(p)) { if (bv(i) && p < kSounds) kit_.choke(p); refresh_ = true; return say(SParam, i); }
        switch (i)
        {
        case p_pattern: choose(iv(i) - 1); break;
        case p_dial: turnDial(); break;
        case p_mode: case p_row: extra_ = XNone; dialStale_ = true; say(SItem, 0); break;
        case p_up: case p_down:
            extra_ = XNone;
            setValue(p_row, (float)((iv(p_row) - 1 + (i == p_up ? 4 : 1)) % 5 + 1));
            dialStale_ = true; say(SItem, 0); break;
        case p_play: if (bv(i)) start(false); else halt(false); break;
        case p_stop: setValue(p_play, 0); if (bv(p_rec)) setValue(p_rec, 0); halt(true); cursor_ = 0; break;
        case p_rec: if (bv(i)) { if (run_) words(WLiveRec); else { words(WStepRec); cursor_ = (iv(p_view) - 1) * 16; sel_ = cursor_; } } break;
        case p_tap: tapKey(); break;
        case p_roll: break;
        case p_patset: if (bv(i)) { setValue(p_keyb, 0); setValue(p_shift, 0); setValue(p_bank, (float)(cur_ / 16 + 1)); } say(SPattern, 0); break;
        case p_keyb: if (bv(i)) setValue(p_patset, 0); break;
        case p_write: writeKey(); break;
        case p_left: case p_right: select(i == p_right ? 1 : -1); break;
        case p_part: part_ = mpc::clamp(iv(i), 0, kParts - 1); refresh_ = dialStale_ = true; say(SPart, 0); break;
        case p_prev: case p_next: pick((part_ + (i == p_next ? 1 : kParts - 1)) % kParts); say(SPart, 0); break;
        case p_kw: if (part_ == kAccent) { words(WOnlyLevel); break; } cycle(prm(part_, oSmp)); break;
        case p_km: if (part_ == kAccent) { words(WOnlyLevel); break; } cycle(prm(part_, oMot)); break;
        case p_kfx: cycle(p_fxtype); break;
        case p_bup: slots_.command(CUp); break;
        case p_bdown: slots_.command(CDown); break;
        case p_bback: slots_.command(CBack); break;
        case p_bload: case p_sclear: case p_snorm:
            if (part_ == kAccent) { words(WOnlyLevel); break; }
            slots_.look(iv(prm(part_, oSmp))); slots_.command(i == p_bload ? CLoad : i == p_sclear ? CClear : CNorm); break;
        case p_bk1: case p_bk2: case p_bk3: case p_bk4: case p_bk5: case p_bk6: case p_bk7: slots_.command((uint32_t)CLine << (i - p_bk1)); break;
        case p_slotm: case p_slotp:
            if (part_ == kAccent) { words(WOnlyLevel); break; }
            setSound(prm(part_, oSmp), (float)((iv(prm(part_, oSmp)) + (i == p_slotp ? 1 : kSlots - 1)) % kSlots)); say(SPart, 0); break;
        case p_sprev: if (part_ < kSounds) { handPiece(part_); fire(part_, gainOf(100), 0); } break;
        case p_resamp: resampleKey(); break;
        case p_mutek: if (bv(i)) words(WMuteKeys); break;
        case p_view: case p_sview: case p_slane: case p_lane: refresh_ = true; if (i == p_lane) say(SParam, i); break;
        case p_song: if (bv(i) && !songReady()) { setValue(i, 0); words(WNoSong); break; } follows_ = false; slot_ = (songFrom() + kSong - 1) % kSong; rep_ = 99; songOfs_ = 0; dialStale_ = true; break;
        case p_songpos: dialStale_ = true; break;
        case p_shift: break;
        default: say(SParam, i); dialStale_ = true; break;
        }
    }
    void cycle(int id) { setSound(id, (float)((iv(id) + 1) % ((int)param(id).max + 1))); touched_ = id; dialStale_ = true; say(SParam, id); }
    void select(int d)
    {
        if (bv(p_patset)) return setValue(p_bank, (float)mpc::clamp(iv(p_bank) + d, 1, 4));
        if (bv(p_keyb)) { setValue(p_octave, (float)mpc::clamp(iv(p_octave) + d, -2, 2)); return say(SParam, p_octave); }
        setValue(p_view, (float)mpc::clamp(iv(p_view) + d, 1, 4)); setValue(p_sview, v_[p_view]);
        if (stepRec()) cursor_ = (iv(p_view) - 1) * 16;
        refresh_ = true;
    }
    void partKey(int k)
    {
        if (k == KMute) return setValueAnd(p_mutek, WMuteKeys);
        if (k == KSolo) { setValue(p_solo, bv(p_solo) ? 0.0f : 1.0f); return say(SParam, p_solo); }
        if (k > KSolo)                                  // Reverse, Effect, Roll of the chosen part
        {
            if (part_ == kAccent) return words(WOnlyLevel);
            return cycle(prm(part_, k == KRev ? (int)Rev : k == KFx ? (int)Fx : oRoll));
        }
        if (bv(p_mutek)) return toggleMute(k);
        pick(k);
        if (k == kAccent) { if (bv(p_rec)) record(k, 127, 0); return say(SPart, 0); }
        playOfs_ = 0;
        say(SPart, 0);
        handPiece(k);
        record(k, 110, 0);
        fire(k, gainOf(110), 0);
    }
    void setValueAnd(int id, int word) { setValue(id, bv(id) ? 0.0f : 1.0f); if (bv(id)) words(word); }
    void stepKey(int k)
    {
        const int p = part_, i = (iv(p_view) - 1) * 16 + k;
        if (bv(p_shift)) { setValue(p_shift, 0); return function(p, k); }
        if (bv(p_patset))
        {
            const int q = (iv(p_bank) - 1) * 16 + k;
            if (extra_ == XWrite) { target_ = q; dialStale_ = true; return say(SItem, 0); }
            return choose(q);
        }
        if (bv(p_keyb))                                  // key 4 is the part as it is, the others lie round it like a keyboard's
        {
            if (p >= kSounds) return;
            const int ofs = mpc::clamp(k - 3 + 12 * iv(p_octave), -kTune, kTune);
            keyLit_ = k; keyAt_ = clock_; playOfs_ = ofs; if (p == Slice) piece_ = k; record(p, 100, ofs); return fire(p, gainOf(100), ofs);
        }
        sel_ = i; dialStale_ = true;
        if (stepRec()) { cursor_ = i; return say(SStep, 0); }
        const int row = iv(p_row) - 1;
        if (iv(p_mode) == MPattern && extra_ == XNone && (row == 2 || row == 3)) return say(SStep, 0);      // Level and Pitch pick a step
        Step s = pat().get(p, i); s.on = !s.on; if (p == kAccent && s.on && s.level == 100) s.level = 127; pat().put(p, i, s);
        refresh_ = true;
        say(SStep, 0);
    }
    void tapKey()
    {
        if (stepRec()) { const int i = wrap(part_, cursor_); Step s = pat().get(part_, i); s.on = false; pat().put(part_, i, s); refresh_ = true; words(WRest); return advance(part_); }
        if (iv(p_tempo) <= 19) { if (run_) restart_ = true; return; }          // the MPC has the tempo: step 1 on the next step
        const double gap = clock_ - lastTap_; lastTap_ = clock_;
        if (gap < 0.2 || gap > 2.5) { taps_ = 0; return; }
        tapSum_ = taps_ ? tapSum_ * 0.6 + gap * 0.4 : gap; ++taps_;
        setValue(p_tempo, (float)std::lround(mpc::clamp(60 / tapSum_, 20.0, 300.0))); dialStale_ = true; say(SParam, p_tempo);
    }
    void writeKey()
    {
        if (locked()) return;
        if (extra_ != XWrite) { extra_ = XWrite; target_ = cur_; dialStale_ = true; return words(WWrite); }
        extra_ = XNone; dialStale_ = true;
        bank_.written[target_].copy(pat());
        if (target_ != cur_) { bank_.now[target_].copy(pat()); choose(target_); }
        words(WWritten);
    }
    void clearMotion(int p) { if (p < kSounds) for (int m = p * kKnobs; m < (p + 1) * kKnobs; ++m) for (int s = 0; s < kSteps; ++s) pat().setMotion(m, s, 0); }
    void function(int p, int k)                         // Shift and a step key: what is printed under the keys
    {
        if (k < 4) { for (int q = 0; q < kParts; ++q) setSound(lenOf(q), (float)(16 * (k + 1))); relen(); refresh_ = true; return say(SParam, lenOf(p)); }
        if (k < 7) { setSound(p_scale, (float)(k == 6 && iv(p_scale) == 2 ? 3 : k - 4)); relen(); follows_ = false; if (run_ && !host_) lineUp(); return say(SParam, p_scale); }
        if (k == 7) { extra_ = XSwing; dialStale_ = true; return say(SParam, p_swing); }
        if (k == 9)
        {
            copy_.copyPart(p, pat(), p); copied_ = p;
            if (p < kSounds) for (int s = 0; s < kPart; ++s) copySound_[s] = norm_[prm(p, s)];
            return words(WCopied);
        }
        if (locked()) return;
        switch (k)
        {
        case 8: keepUndo(); extra_ = XMove; shift_ = 0; movePart_ = p; dialStale_ = true; return words(WMove);
        case 10: keepUndo(); clearMotion(p); words(WNoMotion); break;
        case 11: keepUndo(); for (int s = 0; s < kSteps; ++s) pat().put(p, s, Step()); clearMotion(p); words(WCleared); break;
        case 12:
            if (copied_ < 0) return words(WNoCopy);
            keepUndo(); pat().copyPart(p, copy_, copied_);
            if (p < kSounds && copied_ < kSounds && kindOf(p) == kindOf(copied_))      // the slice part takes steps only
                for (int s = 0; s < kPart; ++s) if (soundOf_[prm(p, s)] >= 0) { setNorm(prm(p, s), copySound_[s]); keepSound(prm(p, s)); }
            relen(); words(WPasted); break;
        case 13: keepUndo(); random(p); words(WRandom); break;
        case 14:
            if (undoOf_ != cur_) return words(WNoUndo);
            spare_.copy(pat()); pat().copy(undo_); undo_.copy(spare_); take(cur_); words(WUndone); break;
        case 15: keepUndo(); pat().copy(bank_.written[cur_]); take(cur_); words(WReloaded); break;
        default: break;
        }
        refresh_ = true;
    }
    void random(int p)
    {
        // how likely a hit is on beats 1 and 3, on 2 and 4, on the eighths between, on the sixteenths
        static const float odds[kParts][4] = {{0.92f, 0.45f, 0.30f, 0.12f}, {0.06f, 0.92f, 0.10f, 0.14f}, {0.72f, 0.78f, 0.84f, 0.50f}, {0.04f, 0.05f, 0.62f, 0.06f},
                                              {0.02f, 0.80f, 0.08f, 0.08f}, {0.18f, 0.22f, 0.20f, 0.14f}, {0.12f, 0.12f, 0.20f, 0.16f}, {0.22f, 0.15f, 0.36f, 0.24f},
                                              {0.10f, 0.10f, 0.30f, 0.20f}, {0.90f, 0.85f, 0.75f, 0.55f}, {0.60f, 0.50f, 0.28f, 0.14f}};
        const int len = iv(lenOf(p));
        for (int i = 0; i < len; ++i)
        {
            if (i >= 16 && rng_.uni() < 0.75f) { pat().put(p, i, pat().get(p, i - 16)); continue; }          // later bars mostly repeat the first
            Step s; const int q = i % 8 == 0 ? 0 : i % 8 == 4 ? 1 : i % 2 == 0 ? 2 : 3;
            s.on = rng_.uni() < odds[p][q];
            s.level = p == kAccent ? 127 : (q < 2 ? 100 : 70) + (int)(rng_.next() % 24) - 4;
            if ((p == P7A || p == P7B) && rng_.uni() < 0.3f) { static const int tones[] = {-12, -7, -5, 0, 3, 5, 7, 12}; s.pitch = tones[rng_.next() % 8]; }
            s.roll = p != kAccent && rng_.uni() < 0.06f ? 1 + (int)(rng_.next() % 3) : 0;
            pat().put(p, i, s);
        }
    }
    void rotate(int p, int d)
    {
        const int len = iv(lenOf(p)); uint32_t s[kSteps]; uint8_t m[kSteps];
        for (int i = 0; i < len; ++i) s[i] = pat().step[p][i].load(std::memory_order_relaxed);
        for (int i = 0; i < len; ++i) pat().step[p][(((i + d) % len) + len) % len].store(s[i], std::memory_order_relaxed);
        if (p < kSounds) for (int k = p * kKnobs; k < (p + 1) * kKnobs; ++k)
        {
            for (int i = 0; i < len; ++i) m[i] = (uint8_t)pat().motion(k, i);
            for (int i = 0; i < len; ++i) pat().setMotion(k, (((i + d) % len) + len) % len, m[i]);
        }
        refresh_ = true;
    }

    // ---- the faders of the STEPS and SONG pages -------------------------------------------------------------------------------
    static int moveOf(int p, int lane)                  // the motion lane behind a fader lane; -1 = none
    {
        const int k = lane - kStepLanes;
        return k < 0 ? -1 : k >= kKnobs ? kDelayMoves + k - kKnobs : p < kSounds ? p * kKnobs + k : -1;
    }
    static float laneOf(const Pattern& a, int p, int lane, int i)
    {
        const Step s = a.get(p, i);
        switch (lane)
        {
        case LLevel: return (float)(s.level - 1) / 126;
        case LPitch: return (float)(s.pitch + kTune) / (2 * kTune);
        case LRoll: return (float)s.roll / (kRolls - 1);
        case LChance: return (float)(s.chance - 1) / 9;
        default: { const int m = moveOf(p, lane); return m < 0 ? 0 : (float)a.motion(m, i) / 128; }
        }
    }
    void fader(int k)
    {
        const int p = part_, lane = iv(p_lane), i = (iv(p_view) - 1) * 16 + k; const float x = v_[p_f1 + k];
        Step s = pat().get(p, i); const int pitch = s.pitch;
        switch (lane)
        {
        case LLevel: s.level = 1 + (int)std::lround(x * 126); break;
        case LPitch: s.pitch = (int)std::lround(x * 2 * kTune) - kTune; break;
        case LRoll: s.roll = (int)std::lround(x * (kRolls - 1)); break;
        case LChance: s.chance = 1 + (int)std::lround(x * 9); break;
        default:
        {
            const int m = moveOf(p, lane);
            if (m < 0) { refresh_ = true; return words(WOnlyLevel); }
            pat().setMotion(m, i, (int)std::lround(x * 128));
            const int sw = m >= kFxMoves ? (int)p_fxmot : m >= kDelayMoves ? (int)p_dmot : prm(p, oMot);
            if (x > 0 && iv(sw) == 0) setSound(sw, 1);
        }
        }
        pat().put(p, i, s);
        sel_ = i; dialStale_ = true; say(SParam, p_f1 + k);
        if (lane == LPitch && s.pitch != pitch && !run_) piece_ = i;
        if (lane == LPitch && s.pitch != pitch && !run_) fire(p, gainOf(s.level), s.pitch);          // a taste of the step while stopped
    }
    void laneText(int p, int lane, float x, char* b, size_t n) const
    {
        switch (lane)
        {
        case LLevel: std::snprintf(b, n, "%d", 1 + (int)std::lround(x * 126)); break;
        case LPitch: { const int t = (int)std::lround(x * 2 * kTune) - kTune; std::snprintf(b, n, t ? "%+d" : "%d", t); break; }
        case LRoll: std::snprintf(b, n, "x%s", kRollText[(int)std::lround(x * (kRolls - 1))]); break;
        case LChance: std::snprintf(b, n, "%d%%", 10 + 10 * (int)std::lround(x * 9)); break;
        default: { const int m = (int)std::lround(x * 128); if (m == 0 || moveOf(p, lane) < 0) std::snprintf(b, n, "-"); else std::snprintf(b, n, "%d", m - 1); }
        }
    }
    static float toSong(const Slot& s, int lane) { return lane == 0 ? s.pattern.load() / 64.0f : lane == 1 ? (s.repeats.load() - 1) / 15.0f : (s.ofs.load() + 24) / 48.0f; }
    static int fromSong(int lane, float x) { return lane == 0 ? (int)std::lround(x * 64) : lane == 1 ? 1 + (int)std::lround(x * 15) : (int)std::lround(x * 48) - 24; }
    void setSlot(int i, int lane, float x)
    {
        Slot& s = bank_.song[i]; const int v = fromSong(lane, x);
        if (lane == 0) s.pattern = (uint8_t)v; else if (lane == 1) s.repeats = (uint8_t)v; else s.ofs = (int8_t)v;
    }
    void songFader(int k)
    {
        const int i = (iv(p_sview) - 1) * 16 + k;
        setSlot(i, iv(p_slane), v_[p_sf1 + k]);
        setValue(p_songpos, (float)(i + 1)); dialStale_ = true; say(SParam, p_sf1 + k);
    }
    static void songText(int lane, int v, char* b, size_t n)
    {
        if (lane == 0) { if (v == 0) std::snprintf(b, n, "End"); else std::snprintf(b, n, "%c.%02d", "AbCd"[(v - 1) / 16 & 3], (v - 1) % 16 + 1); }
        else if (lane == 1) std::snprintf(b, n, "x%d", v);
        else std::snprintf(b, n, v ? "%+d" : "%d", v);
    }

    // ---- the dial: it turns the lit row of the lit column, or what a key asked for ----------------------------------------------
    // An item is a parameter, or minus one of these
    enum { INone = -1, ILevel = -2, IPitch = -3, ICursor = -4, ISlotPattern = -5, ISlotRepeats = -6, ISlotOfs = -7, IMove = -8, ITarget = -9 };
    static int item(int mode, int row)
    {
        static const int table[4][5] = {{p_pattern, p_tempo, ILevel, IPitch, ICursor}, {p_song, p_songpos, ISlotPattern, ISlotRepeats, ISlotOfs},
                                        {p_metro, p_rtype, p_start, p_protect, p_follow}, {p_notes, p_chan, p_velo, p_knobs, p_base}};
        return table[mpc::clamp(mode, 0, 3)][mpc::clamp(row, 0, 4)];
    }
    int nowItem() const
    {
        switch (extra_) { case XSwing: return p_swing; case XMove: return IMove; case XWrite: return ITarget; default: break; }
        return item(iv(p_mode), iv(p_row) - 1);
    }
    float itemNorm(int it)
    {
        const Slot& t = bank_.song[iv(p_songpos) - 1];
        switch (it)
        {
        case ILevel: return laneOf(pat(), part_, LLevel, sel_);
        case IPitch: return laneOf(pat(), part_, LPitch, sel_);
        case ICursor: return (float)cursor_ / 63;
        case ISlotPattern: return toSong(t, 0);
        case ISlotRepeats: return toSong(t, 1);
        case ISlotOfs: return toSong(t, 2);
        case IMove: return (float)(shift_ + 16) / 32;
        case ITarget: return (float)target_ / 63;
        default: return it >= 0 ? norm_[it] : 0;
        }
    }
    void turnDial()
    {
        const int it = nowItem(); const float x = norm_[p_dial];
        Step s = pat().get(part_, sel_);
        const int slot = iv(p_songpos) - 1;
        switch (it)
        {
        case ILevel: s.level = 1 + (int)std::lround(x * 126); s.on = true; pat().put(part_, sel_, s); refresh_ = true; break;
        case IPitch:
        {
            const int n = (int)std::lround(x * 2 * kTune) - kTune;
            if (n != s.pitch && !run_) fire(part_, gainOf(s.level), n);
            s.pitch = n; s.on = true; pat().put(part_, sel_, s); refresh_ = true; break;
        }
        case ICursor: cursor_ = wrap(part_, (int)std::lround(x * 63)); sel_ = cursor_; setValue(p_view, (float)(cursor_ / 16 + 1)); refresh_ = true; break;
        case ISlotPattern: setSlot(slot, 0, x); refresh_ = true; break;
        case ISlotRepeats: setSlot(slot, 1, x); refresh_ = true; break;
        case ISlotOfs: setSlot(slot, 2, x); refresh_ = true; break;
        case IMove: { const int d = (int)std::lround(x * 32) - 16; rotate(movePart_, d - shift_); shift_ = d; break; }
        case ITarget: target_ = (int)std::lround(x * 63); break;
        default:
            if (it >= 0)
            {
                const float was = v_[it], to = param(it).toPlain(x);
                if (to == was) break;
                setValue(it, to); changed(it); dialStale_ = false;
            }
        }
        say(it == ILevel || it == IPitch ? SStep : SItem, 0);
    }
    void itemName(int it, char* b, size_t n) const
    {
        const char* t = it == ILevel ? "Step Level" : it == IPitch ? "Step Pitch" : it == ICursor ? "Step Rec" : it == ISlotPattern ? "Song Pattern" : it == ISlotRepeats ? "Repeats"
                        : it == ISlotOfs ? "Tune Ofs" : it == IMove ? "Move" : it == ITarget ? "Write to" : it >= 0 ? param(it).name.c_str() : "";
        std::snprintf(b, n, "%s", t);
    }
    void itemText(int it, char* b, size_t n) const       // from any thread: the shared copies only
    {
        const int s = shownStep_.load(std::memory_order_relaxed), v = shownItem_.load(std::memory_order_relaxed);
        switch (it)
        {
        case ILevel: std::snprintf(b, n, "%d", Step((uint32_t)s).level); break;
        case IPitch: { const int t = Step((uint32_t)s).pitch; std::snprintf(b, n, t ? "%+d st" : "%d st", t); break; }
        case ICursor: std::snprintf(b, n, "%d", v + 1); break;
        case ISlotPattern: songText(0, v, b, n); break;
        case ISlotRepeats: songText(1, v, b, n); break;
        case ISlotOfs: songText(2, v, b, n); break;
        case IMove: std::snprintf(b, n, v ? "%+d" : "%d", v); break;
        case ITarget: std::snprintf(b, n, "%c.%02d", "AbCd"[v / 16 & 3], v % 16 + 1); break;
        default:
            if (it >= 0) { std::string t; const float x = get(it); if (!const_cast<TribalSamplez*>(this)->formatValue(it, x, t)) t = param(it).display(x); std::snprintf(b, n, "%s", t.c_str()); }
        }
    }

    // ---- the read-outs ----------------------------------------------------------------------------------------------------------
    void say(int kind, int a) { sayKind_ = kind; sayWhat_ = a; sayLeft_ = kind == SPattern ? 0 : 2.2f; sayNew_ = true; }
    void words(int w) { say(SWords, w); }
    void patternName(int i, char* b, size_t n) const
    {
        i = mpc::clamp(i, 0, kPatterns - 1);
        std::snprintf(b, n, "%c.%02d %s", "AbCd"[i / 16], i % 16 + 1, i < kFactoryCount ? kFactory[i].name : "Empty");
    }
    void readOut(char* b, size_t n) const                // the text of the small window, on the host's thread
    {
        char t[40], u[40];
        const int said = said_.load(std::memory_order_relaxed), kind = said >> 16, what = said & 0xffff;
        if (kind == SParam && what < Count)
        {
            std::string v; const float x = get(what);
            if (!const_cast<TribalSamplez*>(this)->formatValue(what, x, v)) v = param(what).display(x);
            if (what >= p_f1 && what < p_f1 + 16)        // a fader says what it stands for
                std::snprintf(b, n, "Step %d %s %s", (getInt(p_view) - 1) * 16 + what - p_f1 + 1, kLaneText[mpc::clamp(getInt(p_lane), 0, kLanes - 1)], v.c_str());
            else if (what >= p_sf1 && what < p_sf1 + 16)
                std::snprintf(b, n, "Song %d %s %s", (getInt(p_sview) - 1) * 16 + what - p_sf1 + 1, param(p_slane).choices[(size_t)getInt(p_slane)].c_str(), v.c_str());
            else std::snprintf(b, n, "%s  %s", param(what).name.c_str(), v.c_str());
        }
        else if (kind == SStep)
        {
            const Step s((uint32_t)shownStep_.load(std::memory_order_relaxed)); const int at = shownAt_.load(std::memory_order_relaxed), p = mpc::clamp(at / 64, 0, kParts - 1);
            if (!s.on) std::snprintf(b, n, "%s  %d  off", kPartText[p], at % 64 + 1);
            else if (s.pitch) std::snprintf(b, n, "%s  %d  level %d  %+d st", kPartText[p], at % 64 + 1, s.level, s.pitch);
            else std::snprintf(b, n, "%s  %d  level %d", kPartText[p], at % 64 + 1, s.level);
        }
        else if (kind == SItem) { const int it = itemNow_.load(); itemName(it, t, sizeof t); itemText(it, u, sizeof u); std::snprintf(b, n, "%s  %s", t, u); }
        else if (kind == SWords) std::snprintf(b, n, "%s", kWords[what]);
        else if (kind == SPart)
        {
            const int p = mpc::clamp(shownAt_.load(std::memory_order_relaxed) / 64, 0, kParts - 1);
            if (p == kAccent) std::snprintf(b, n, "%s", kPartText[p]); else std::snprintf(b, n, "%s  %s", kPartText[p], slots_.name(getInt(prm(p, oSmp))).c_str());
        }
        else patternName(shownItem2_.load(std::memory_order_relaxed), b, n);
    }
    static int seg(char c, bool dot = false)
    {
        if (dot) for (int i = 0; kSegDots[i]; ++i) if (kSegDots[i] == c) return (int)std::strlen(kSegChars) + i;
        for (int i = 0; kSegChars[i]; ++i) if (kSegChars[i] == c) return i;
        return 0;
    }
    void digits(char a, char b, char c, bool dot = false) { setValue(p_d1, (float)seg(a, dot)); setValue(p_d2, (float)seg(b)); setValue(p_d3, (float)seg(c)); }
    void number(int v)
    {
        const int a = std::min(999, std::abs(v)); char t[8];
        std::snprintf(t, sizeof t, "%3d", a);
        if (v < 0) t[a >= 10 ? 0 : 1] = '-';
        digits(t[0], t[1], t[2]);
    }
    void patternDigits(int i) { digits("AbCd"[i / 16], (char)('0' + (i % 16 + 1) / 10), (char)('0' + (i % 16 + 1) % 10), true); }
    void itemDigits(int it)
    {
        const Step s = pat().get(part_, sel_); const int v = shownItem_.load(std::memory_order_relaxed);
        switch (it)
        {
        case ILevel: return number(s.level);
        case IPitch: return number(s.pitch);
        case ICursor: return digits('S', (char)('0' + (v + 1) / 10), (char)('0' + (v + 1) % 10), true);
        case ISlotPattern: if (v == 0) return digits('E', 'n', 'd'); return patternDigits(v - 1);
        case ITarget: if (blink()) return patternDigits(v); return digits(' ', ' ', ' ');
        default: if (it >= 0) return paramDigits(it); return number(v);
        }
    }
    void paramDigits(int i)
    {
        if (i == p_pattern) return patternDigits(queued_ >= 0 && blink() ? queued_ : cur_);
        if (i == p_tempo) { if (iv(i) <= 19) return digits('S', 'y', 'n'); return number(iv(i)); }
        if (i >= p_f1 && i < p_f1 + 16)
        {
            const int lane = iv(p_lane), at = (iv(p_view) - 1) * 16 + i - p_f1; const Step s = pat().get(part_, at);
            if (lane == LLevel) return number(s.level);
            if (lane == LPitch) return number(s.pitch);
            if (lane == LRoll) return number(kRollHits[s.roll]);
            if (lane == LChance) return number(s.chance * 10);
            const int m = moveOf(part_, lane), x = m < 0 ? 0 : pat().motion(m, at);
            if (x == 0) return digits('o', 'F', 'F');
            return number(x - 1);
        }
        const mpc::Param& q = param(i);
        if (q.kind == mpc::Param::Kind::Bool || (q.kind == mpc::Param::Kind::Choice && q.max == 1)) return bv(i) ? digits('o', 'n', ' ') : digits('o', 'F', 'F');
        if (q.kind == mpc::Param::Kind::Choice) return number(iv(i) + 1);
        if (q.kind == mpc::Param::Kind::Int || q.min < 0) return number(iv(i));
        number((int)std::lround(norm_[i] * 127));       // like the instrument this one is modelled on: 0 to 127
    }
    bool blink() const { return std::fmod(clock_, 0.4) < 0.22; }

    // The Sample Bank knob: a file of the plugin's Banks folder goes into the chosen part's slot, as LOAD does. It follows that
    // slot. The files themselves are read on the file thread (Slots.h).
    void banksTick()
    {
        const float x = getNormalised(p_sbank);                 // past the lamps, so scan() does not look at it
        norm_[p_sbank] = x; v_[p_sbank] = param(p_sbank).toPlain(x);
        if (slots_.serial() != bankSerial_)                     // the list may be another one: the same number has another name
        {
            bankSerial_ = slots_.serial();
            if (!dirty_[p_sbank]) { dirty_[p_sbank] = true; ++dirtyCount_[slow_[p_sbank]]; }
        }
        const int n = bankKnob_.turned(iv(p_sbank), quiet_ > 0, 10);
        const int slot = part_ < kSounds ? iv(prm(part_, oSmp)) : -1;           // Accent has no sound
        if (n == 0) slots_.bank(0, 0);
        else if (n > 0) { if (slot < 0) { words(WOnlyLevel); bankKey_ = ~0u; } else slots_.bank(slot, n); }
        if (!bankKnob_.idle()) return;
        const uint32_t key = slot < 0 ? 0xFFFFFF00u : slots_.bankAt();
        if (slot >= 0 && (int)((key >> 8) & 255) != slot) return;              // the file thread has not looked at this slot yet
        if (key == bankKey_) return;
        bankKey_ = key;
        setValue(p_sbank, (float)(key & 255)); bankKnob_.set((int)(key & 255));
    }
    void panel()                                        // about 80 times a second: knobs, faders, grid, dial, digits, lamps
    {
        const int it = nowItem(), slot = iv(p_songpos) - 1, p = part_;
        if (bv(p_follow) && run_ && !bv(p_rec) && at_[p] >= 0 && at_[p] / 16 + 1 != iv(p_view)) { setValue(p_view, (float)(at_[p] / 16 + 1)); refresh_ = true; }
        const int slot0 = p < kSounds ? iv(prm(p, oSmp)) : 0;
        slots_.look(slot0);
        banksTick();
        const int ser = slots_.serial() * 4096 + p * 64 + slot0;            // any change of the files' texts, the part or its slot
        if (ser != seenText_)
        {
            seenText_ = ser; textN_ = textN_ % 999 + 1;
            for (int k : {p_wl, p_wl2, p_bl1, p_bl2, p_bl3, p_bl4, p_bl5, p_bl6, p_bl7, p_bpath, p_bstat, p_sname, p_sinfo, p_smem}) setValue(k, (float)textN_);
        }
        // shared copies for the text
        const uint32_t st = pat().step[p][sel_].load(std::memory_order_relaxed);
        int x = 0;
        switch (it)
        {
        case ICursor: x = cursor_; break;
        case ISlotPattern: x = bank_.song[slot].pattern.load(); break;
        case ISlotRepeats: x = bank_.song[slot].repeats.load(); break;
        case ISlotOfs: x = bank_.song[slot].ofs.load(); break;
        case IMove: x = shift_; break;
        case ITarget: x = target_; break;
        default: break;
        }
        bool text = sayNew_ || itemNow_.exchange(it) != it || shownItem_.exchange(x) != x || shownStep_.exchange((int)st) != (int)st;
        shownAt_.store(p * 64 + sel_);
        text |= shownItem2_.exchange(cur_) != cur_;
        if (refresh_)
        {
            refresh_ = false;
            const int v = (iv(p_view) - 1) * 16, sv = (iv(p_sview) - 1) * 16;
            for (int k = 0; k <= p_e_mute - p_e_pitch; ++k) { const int id = behind(p, k); setNorm(p_e_pitch + k, id >= 0 ? norm_[id] : param(p_e_pitch + k).toNormalised(0)); }
            for (int k = 0; k < 16; ++k) setNorm(p_f1 + k, laneOf(pat(), p, iv(p_lane), v + k));
            for (int k = 0; k < 16; ++k) setNorm(p_sf1 + k, toSong(bank_.song[sv + k], iv(p_slane)));
            for (int q = 0; q < kParts; ++q) for (int k = 0; k < 16; ++k) setNorm(p_g1_1 + 16 * q + k, (float)(pat().step[q][v + k].load(std::memory_order_relaxed) & 1));
            dialStale_ = true;
        }
        if (dialStale_) { dialStale_ = false; setNorm(p_dial, itemNorm(it)); }

        // the small window falls back to the pattern's name, the digits to the dial's item
        const bool still = sayLeft_ <= 0 && extra_ != XWrite && extra_ != XMove;
        const int said = still ? (stepRec() ? SStep << 16 : SPattern << 16) : (sayKind_ << 16 | sayWhat_);
        if (said_.exchange(said) != said) text = true;
        sayNew_ = false;
        if (text) setValue(p_info, (float)((iv(p_info) + 1) % 1000));
        if (sayLeft_ > 0 && sayKind_ == SParam) paramDigits(sayWhat_);
        else if (stepRec() && extra_ == XNone) digits('S', (char)('0' + (cursor_ + 1) / 10), (char)('0' + (cursor_ + 1) % 10), true);
        else itemDigits(it);

        // lamps
        const int bar = iv(p_view), now = run_ && at_[p] >= 0 ? at_[p] / 16 + 1 : 0;
        setValue(p_bars, (float)(now * 5 + (bv(p_patset) ? iv(p_bank) : bar)));
        setValue(p_peak, peakLeft_ > 0 ? 1.0f : 0.0f);
        setValue(p_beat, run_ && clock_ - beatAge_ < 0.09 ? 1.0f : 0.0f);
        setValue(p_wlamp, extra_ == XWrite && blink() ? 1.0f : 0.0f);
        setValue(p_orig, touched_ >= 0 && std::fabs(norm_[touched_] - bank_.written[cur_].sound[soundOf_[touched_]].load(std::memory_order_relaxed)) < 0.006f ? 1.0f : 0.0f);
        setValue(p_fxn, (float)iv(p_fxtype));
        setValue(p_ml, p == kAccent ? 0.0f : (float)iv(prm(p, oMot)));
        setValue(p_rlamp, sampling_ == 2 || (sampling_ == 1 && blink()) ? 1.0f : 0.0f);
        for (int k = 0; k < 16; ++k) setValue(p_l1 + k, (float)keyLamp(k, (bar - 1) * 16 + k));
        for (int k = 0; k < 16; ++k) setValue(p_pl1 + k, (float)partLamp(k));
        for (int q = 0; q < kParts; ++q) setValue(p_at1 + q, run_ && at_[q] >= 0 && at_[q] / 16 + 1 == bar ? (float)(at_[q] % 16 + 1) : 0.0f);
        const int sv = (iv(p_sview) - 1) * 16, slots = songSlots();
        for (int k = 0; k < 16; ++k)
        {
            const int i = sv + k; int f = i < slots ? 1 : 0;
            if (bv(p_song) && run_ && i == slot_) f = 2; else if (i == slot) f = 3;
            setValue(p_sl1 + k, (float)f);
        }
    }
    int partLamp(int k)                                  // 0 dark, 1 lit, 2 sounding, 3 soft
    {
        switch (k)
        {
        case KSolo: return bv(p_solo) ? 1 : 0;
        case KRev: return part_ < kSounds && bv(prm(part_, Rev)) ? 1 : 0;
        case KFx: return part_ < kSounds && bv(prm(part_, Fx)) ? 1 : 0;
        case KRollKey: return part_ < kSounds && bv(prm(part_, oRoll)) ? 1 : 0;
        case KMute: return bv(p_mutek) ? 1 : 0;
        default: break;
        }
        const bool muted = bv(muteOf(k));
        if (clock_ - flash_[k] < 0.075) return 2;
        if (bv(p_mutek)) return muted ? 0 : 1;
        return k == part_ ? 1 : 0;
    }
    int keyLamp(int k, int i)                            // the same four, for a step key of the chosen part
    {
        const int p = part_;
        if (bv(p_shift)) return k < 4 ? (iv(lenOf(p)) == 16 * (k + 1) ? 1 : 3) : k < 7 ? (iv(p_scale) == k - 4 ? 1 : 3) : 3;
        if (bv(p_patset))
        {
            const int q = (iv(p_bank) - 1) * 16 + k;
            if (extra_ == XWrite) return q == target_ && blink() ? 2 : 0;
            return q == cur_ ? 2 : q == queued_ && blink() ? 1 : 0;
        }
        if (bv(p_keyb)) return k == keyLit_ && clock_ - keyAt_ < 0.15 ? 2 : k == 3 ? 3 : 0;
        const bool on = pat().get(p, i).on;
        if (run_ && at_[p] == i) return on ? 2 : 3;
        const int row = iv(p_row) - 1;
        const bool pickOne = stepRec() ? i == cursor_ : i == sel_ && iv(p_mode) == MPattern && extra_ == XNone && (row == 2 || row == 3);
        if (pickOne && blink()) return on ? 2 : 3;
        return on ? 1 : 0;
    }

    // ---- state --------------------------------------------------------------------------------------------------------------------
    static constexpr int kPadBase = 36;
    gc::PadMap pads_; int learnFor_ = 0; long learnLeft_ = 0;
    Bank bank_; Pattern undo_, copy_, spare_; Slots slots_; Kit kit_; Rng rng_;
    bool waited_ = false, sampleRuns_ = false; int sampling_ = 0, sampleSlot_ = 0, piece_ = 0, hands_ = 0, seenText_ = -1, textN_ = 0, rollPiece_[kTracks] = {}; long silent_ = 0;
    std::vector<float> kept_;                           // host thread
    std::atomic<unsigned> guard_{0}; std::atomic<int> picked_{-1}; std::atomic<bool> loaded_{false}, fresh_{true};
    std::atomic<int> said_{0}, itemNow_{p_pattern}, shownItem_{0}, shownItem2_{0}, shownStep_{0}, shownAt_{0};
    unsigned seen_ = 0;
    int soundOf_[Count]; bool slow_[Count]; float norm_[Count] = {}, v_[Count] = {}, seenAt_[kLive] = {}; int moved_[kLive] = {}; bool dirty_[Count] = {}; int dirtyCount_[2] = {}, tell_[2] = {};
    gcbanks::Knob bankKnob_; uint32_t bankKey_ = ~0u; int bankSerial_ = 0;
    float budget_ = 0, quiet_ = 2, copySound_[kPart] = {};
    double sr_ = 44100, bpm_ = 120, inc_ = 0.001, stepBeats_ = 0.25, pos_ = 0, anchor_ = 0, bound_ = 16, clock_ = 0, beatAge_ = -1, lastTap_ = -9, tapSum_ = 0.5, keyAt_ = -1;
    bool run_ = false, host_ = false, follows_ = false, restart_ = false, refresh_ = true, dialStale_ = true, sayNew_ = true, line_ = false, settle_ = false, accHeld_ = false, rollHeld_ = false;
    int scale_ = 0, spb_ = 16, count_[kTracks] = {}, longest_ = 16, cur_ = 0, queued_ = -1, taps_ = 0;
    long next_[kTracks] = {}, skip_[kTracks] = {}, beat_ = -1, rollLeft_ = 0, diceOf_ = -1;
    double rollAt_[kTracks] = {}, rollGap_[kTracks] = {}, flash_[kParts] = {};
    int rolls_[kTracks] = {}, at_[kTracks] = {}, rollOfs_[kTracks] = {}, hot_[kMoves] = {}, held_[kMoves] = {};
    float rollGain_[kTracks] = {}, dice_ = 0;
    int slot_ = 0, rep_ = 0, songOfs_ = 0, playOfs_ = 0, keyLit_ = -1;
    int extra_ = XNone, target_ = 0, shift_ = 0, movePart_ = 0, part_ = 0, sel_ = 0, cursor_ = 0, copied_ = -1, undoOf_ = -1, touched_ = -1;
    int sayKind_ = SPattern, sayWhat_ = 0; float sayLeft_ = 0, peakLeft_ = 0, tickLeft_ = 0;
    float volNow_ = 1, click_ = 0, clickPh_ = 0, clickHz_ = 1175;
};

// The house's preset report, with the guard round the two calls in which the host's thread writes many parameters at once.
static VstIntPtr tribalSamplezDispatcher(AEffect* e, VstInt32 op, VstInt32 index, VstIntPtr value, void* ptr, float opt)
{
    typedef gc::PresetReporting<TribalSamplez> Reporting;
    auto* p = e != nullptr && e->object != nullptr ? static_cast<TribalSamplez*>(static_cast<mpc::Plugin*>(e->object)) : nullptr;
    if (op == effClose && p != nullptr) p->stopFiles();
    const bool program = op == effSetProgram && p != nullptr && value >= 0 && value < p->numPrograms(), chunk = op == effSetChunk && p != nullptr;
    if (program || chunk) p->beginLoad();
    if (chunk && ptr != nullptr && value >= 12 && std::memcmp(ptr, "MPCP", 4) == 0) p->padsAsBuilt();
    if (program) p->keepSettings();
    const VstIntPtr r = Reporting::dispatcher(e, op, index, value, ptr, opt);
    if (program) p->giveSettingsBack();
    if (program || chunk) p->endLoad(program ? (int)value : -1);
    return r;
}
template <> inline AEffect* gc::PresetReporting<TribalSamplez>::create(audioMasterCallback host)
{
    if (host != nullptr && host(nullptr, audioMasterVersion, 0, 0, nullptr, 0.0f) == 0) return nullptr;
    AEffect* e = mpc::detail::createEffect(new PresetReporting<TribalSamplez>(), host);
    if (e != nullptr) { e->dispatcher = &tribalSamplezDispatcher; if (e->object != nullptr) static_cast<TribalSamplez*>(static_cast<mpc::Plugin*>(e->object))->startFiles(); }
    return e;
}
GC_PLUGIN_ENTRY(TribalSamplez)
