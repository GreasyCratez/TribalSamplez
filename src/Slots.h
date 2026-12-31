// Slots.h - the 32 sample slots: which file each holds, the browser, loading, and writing what was resampled.
// Who does what: the audio thread only takes a finished Set, raises command bits and fills the record buffer; one low-priority
// thread reads and writes files and writes the page's texts. Nothing here loads in the constructor or in process().
//
// A slot's path: "" empty, "@Name" one of our own sounds in Content/Samples, else a file of the player's.
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 GreasyCratez
#pragma once
#include "Files.h"
#include "gc_banks.h"
#include "ts_params.h"
#include "ts_sounds.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#if defined(__linux__)
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#elif !defined(_WIN32)
#include <sys/stat.h>
#endif

namespace ts {

constexpr int kLines = 7, kRecordSeconds = 10;
struct Set { std::shared_ptr<const Sample> s[kSlots]; };
enum Command { CUp = 1, CDown = 2, CBack = 4, CLoad = 8, CClear = 16, CNorm = 32, CLine = 64 };        // CLine << 0..6: a browser line was touched

class Slots
{
public:
    Slots() { factoryPaths(); }
    ~Slots()
    {
        stop();
        delete pending_.exchange(nullptr); delete retired_.exchange(nullptr);
        delete playing_; delete old_;
    }
    void folder(const std::string& pluginDir) { dir_ = pluginDir; shelf_.look(dir_); }
    void start() { if (!thread_.joinable()) thread_ = std::thread([this] { run(); }); }
    void stop()
    {
        { std::lock_guard<std::mutex> lk(wakeM_); quit_ = true; }
        wake_.notify_all();
        if (thread_.joinable()) thread_.join();
    }
    bool threaded() const { return thread_.joinable(); }
    // the host's thread, once: a moment for the first sounds, so that a quick offline render is not silent
    void waitFirst() const { for (int k = 0; k < 150 && !ready_.load(std::memory_order_acquire); ++k) std::this_thread::sleep_for(std::chrono::milliseconds(10)); }

    // ---- any thread but the audio thread ----------------------------------------------------------------------------------
    std::string path(int i) const { std::lock_guard<std::mutex> lk(m_); return path_[i]; }
    void setPath(int i, const std::string& p, bool norm = false) { std::lock_guard<std::mutex> lk(m_); path_[i] = p; norm_[i] = norm; ++want_[i]; }
    void factoryPaths()
    {
        std::lock_guard<std::mutex> lk(m_);
        for (int i = 0; i < kSlots; ++i) { path_[i] = i < kPreloaded ? std::string("@") + kPreload[i] : std::string(); norm_[i] = false; ++want_[i]; }
    }
    std::string name(int i) const                    // what the panel calls the slot, loaded or not
    {
        std::lock_guard<std::mutex> lk(m_);
        if (path_[i].empty()) return "Empty";
        const std::string n = path_[i][0] == '@' ? path_[i].substr(1) : stem(path_[i]);
        return missing_[i] ? "?" + n : n;
    }
    std::string text(int which) const { std::lock_guard<std::mutex> lk(m_); return which >= 0 && which < kTexts ? text_[which] : std::string(); }
    enum Text { TPath = kLines, TStatus, TSlot, TInfo, TMemory, kTexts };

    void save(std::vector<uint8_t>& o) const
    {
        std::lock_guard<std::mutex> lk(m_);
        o.insert(o.end(), {'S', 'M', 'P', 'L'});
        for (int i = 0; i < kSlots; ++i)
        {
            const size_t n = std::min<size_t>(path_[i].size(), 4000);
            o.push_back(norm_[i] ? 1 : 0); o.push_back((uint8_t)(n & 255)); o.push_back((uint8_t)(n >> 8));
            o.insert(o.end(), path_[i].begin(), path_[i].begin() + (long)n);
        }
    }
    void load(const uint8_t* d, size_t n)
    {
        if (n < 4 || std::memcmp(d, "SMPL", 4) != 0) return;
        size_t at = 4;
        for (int i = 0; i < kSlots && at + 3 <= n; ++i)
        {
            const bool norm = d[at] != 0; const size_t len = (size_t)d[at + 1] | (size_t)d[at + 2] << 8; at += 3;
            if (len > 4000 || at + len > n) return;
            setPath(i, std::string((const char*)d + at, len), norm); at += len;
        }
    }

    // ---- the audio thread -------------------------------------------------------------------------------------------------
    void command(uint32_t bits) { commands_.fetch_or(bits, std::memory_order_acq_rel); }
    void look(int slot) { slot_.store(slot, std::memory_order_relaxed); }
    int serial() const { return serial_.load(std::memory_order_acquire); }
    // the Sample Bank knob: place n of the Banks folder into a slot (n 0: look in the folders again)
    void bank(int slot, int n) { bankAsk_.store(slot << 8 | n, std::memory_order_release); }
    // where the looked-at slot's file is on that knob: (changes of the slot) << 16 | slot << 8 | place
    uint32_t bankAt() const { return bankAt_.load(std::memory_order_acquire); }
    std::string bankText(int n) const { return shelf_.text(n); }
    const Sample* sample(int i) const { return playing_ && i >= 0 && i < kSlots ? playing_->s[i].get() : nullptr; }
    // takes a new set; sounds that left it are faded by drop() and their set goes back once no voice uses() them
    template <class Uses, class Drop> void take(Uses uses, Drop drop)
    {
        if (old_)
        {
            for (int i = 0; i < kSlots; ++i) if (old_->s[i] && uses(old_->s[i].get()) && !holds(*playing_, old_->s[i].get())) return;
            if (retired_.load(std::memory_order_acquire)) return;
            retired_.store(old_, std::memory_order_release); old_ = nullptr;
            return;
        }
        Set* next = pending_.exchange(nullptr, std::memory_order_acq_rel);
        if (!next) return;
        old_ = playing_; playing_ = next;
        if (old_) for (int i = 0; i < kSlots; ++i) if (old_->s[i] && !holds(*playing_, old_->s[i].get())) drop(old_->s[i].get());
    }
    // ---- resampling: the audio thread fills the buffer while state is 1, the file thread takes it at 2 ---------------------
    void sizeRecord(double sr)
    {
        std::lock_guard<std::mutex> lk(recM_);
        recRate_ = (int)std::lround(sr); recState_.store(0);
        for (auto& v : rec_) v.assign((size_t)(sr * kRecordSeconds), 0.0f);
    }
    int recordState() const { return recState_.load(std::memory_order_acquire); }
    void recordStart() { recLen_ = 0; recState_.store(1, std::memory_order_release); }
    bool record(float l, float r)                       // false = the buffer is full
    {
        if ((size_t)recLen_ >= rec_[0].size()) return false;
        rec_[0][(size_t)recLen_] = l; rec_[1][(size_t)recLen_] = r; ++recLen_;
        return true;
    }
    void recordDone(int slot) { recSlot_ = slot; recState_.store(recLen_ > 0 ? 2 : 0, std::memory_order_release); }
    int recorded() const { return recLen_; }

    // ---- the file thread (tests call round() themselves) ------------------------------------------------------------------
    void round()
    {
        delete retired_.exchange(nullptr, std::memory_order_acq_rel);
        if (!listed_) { listed_ = true; openFolder("", ""); say(TStatus, "Pick a file, then LOAD"); }
        if (recState_.load(std::memory_order_acquire) == 2) writeRecording();
        const uint32_t c = commands_.exchange(0, std::memory_order_acq_rel);
        if (c) browse(c);
        bankLoad();
        loadChanged();
        texts();
        bankPlace();
        ready_.store(true, std::memory_order_release);
    }

private:
    static bool holds(const Set& s, const Sample* p) { for (const auto& x : s.s) if (x.get() == p) return true; return false; }
    void run()
    {
#if defined(__linux__)
        setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
#endif
        std::unique_lock<std::mutex> lk(wakeM_);
        while (!quit_)
        {
            lk.unlock(); round(); lk.lock();
            wake_.wait_for(lk, std::chrono::milliseconds(30), [this] { return quit_; });
        }
    }
    void say(int which, const std::string& s)
    {
        { std::lock_guard<std::mutex> lk(m_); if (text_[which] == s) return; text_[which] = s; }
        serial_.fetch_add(1, std::memory_order_acq_rel);
    }
    void bankLoad()
    {
        const int ask = bankAsk_.exchange(-1, std::memory_order_acq_rel);
        if (ask < 0) return;
        const int slot = ask >> 8, n = ask & 255;
        if (n == 0) { if (shelf_.look(dir_)) serial_.fetch_add(1, std::memory_order_acq_rel); return; }
        const std::string file = shelf_.path(n);
        if (file.empty() || slot < 0 || slot >= kSlots) return;
        Audio a;
        if (!loadWav(file, 0.0f, kMaxSeconds, a)) { say(TStatus, "Cannot use " + fitText(stem(file), 20)); return; }
        setPath(slot, file);
        say(TStatus, "Slot " + std::to_string(slot + 1) + ": " + fitText(stem(file), 20));
    }
    void bankPlace()
    {
        const int i = slot_.load(std::memory_order_relaxed);
        std::string p; uint32_t want;
        { std::lock_guard<std::mutex> lk(m_); p = path_[i]; want = want_[i]; }
        const int place = p.empty() || p[0] == '@' ? 0 : shelf_.find(p);
        bankAt_.store((want & 0xFFFFu) << 16 | (uint32_t)i << 8 | (uint32_t)place, std::memory_order_release);
    }
    std::string fileOf(const std::string& p) const
    {
        if (!p.empty() && p[0] == '@') return dir_ + "/Content/Samples/" + p.substr(1) + ".wav";
        return relocate(p, dir_);
    }
    size_t used(int without) const
    {
        size_t sum = 0;
        for (int i = 0; i < kSlots; ++i)
        {
            if (i == without || !have_[i]) continue;
            bool again = false; for (int k = 0; k < i; ++k) again = again || (k != without && have_[k] == have_[i]);
            if (!again) sum += have_[i]->cost();
        }
        return sum;
    }
    void loadChanged()
    {
        bool changed = false;
        for (int i = 0; i < kSlots; ++i)
        {
            std::string p; bool norm; uint32_t want;
            { std::lock_guard<std::mutex> lk(m_); p = path_[i]; norm = norm_[i]; want = want_[i]; }
            if (want == got_[i]) continue;
            got_[i] = want;
            std::shared_ptr<const Sample> s;
            bool missing = false;
            if (!p.empty())
            {
                const std::string key = (norm ? "n" : "-") + p;
                for (int k = 0; k < kSlots && !s; ++k) if (k != i && key_[k] == key) s = have_[k];       // the same file twice is kept once
                if (!s)
                {
                    std::string file = fileOf(p);
                    if (p[0] != '@' && (file.empty() || !fileExists(file))) { shelf_.look(dir_); file = shelf_.path(shelf_.find(p)); }     // the plugin was moved
                    Audio a;
                    if (file.empty() || !fileExists(file)) { missing = true; say(TStatus, "Missing: " + fitText(stem(p[0] == '@' ? p.substr(1) : p), 22)); }
                    else if (!loadWav(file, 0.0f, kMaxSeconds, a)) { missing = true; say(TStatus, "Cannot use " + fitText(stem(file), 20)); }
                    else
                    {
                        const size_t cost = a.L.size() * (a.R.empty() ? 1 : 2);
                        if (used(i) + cost > kMemoryCap) { missing = true; say(TStatus, "Sample memory is full"); }
                        else s = std::shared_ptr<const Sample>(makeSample(std::move(a), norm));
                    }
                }
                key_[i] = s ? key : std::string();
            }
            else key_[i].clear();
            have_[i] = s;
            { std::lock_guard<std::mutex> lk(m_); missing_[i] = missing; }
            changed = true;
        }
        if (!changed) return;
        Set* set = new Set();
        for (int i = 0; i < kSlots; ++i) set->s[i] = have_[i];
        delete pending_.exchange(set, std::memory_order_acq_rel);       // one the audio thread has not taken yet
        serial_.fetch_add(1, std::memory_order_acq_rel);
    }
    void texts()
    {
        const int i = slot_.load(std::memory_order_relaxed);
        char b[96];
        std::snprintf(b, sizeof b, "Slot %02d  %s", i + 1, fitText(name(i), 18).c_str());
        say(TSlot, b);
        const Sample* s = have_[i].get();
        std::string p; bool norm; { std::lock_guard<std::mutex> lk(m_); p = path_[i]; norm = norm_[i]; }
        if (s) std::snprintf(b, sizeof b, "%.2f s, %s%s", (double)s->frames / s->rate, s->channels == 2 ? "stereo" : "mono", norm ? ", normalized" : s->fileSeconds > kMaxSeconds + 0.05 ? ", first 30 s" : "");
        else std::snprintf(b, sizeof b, p.empty() ? "nothing in this slot" : "file not loaded");
        say(TInfo, b);
        std::snprintf(b, sizeof b, "Memory %.1f of %.0f s", (double)used(-1) / 44100.0, (double)kMemoryCap / 44100.0);
        say(TMemory, b);
    }

    // ---- the browser: seven lines round the cursor, any of them can be touched ---------------------------------------------
    void openFolder(const std::string& dir, const std::string& select)
    {
        at_ = dir;
        int other = 0;
        list_ = dir.empty() ? listPlaces(dir_) : listFolder(dir, false, &other);
        if (other > 0) say(TStatus, std::to_string(other) + " AIFF/MP3 here: WAV only");
        cursor_ = 0;
        for (size_t i = 0; i < list_.size(); ++i) if (list_[i].path == select) cursor_ = (int)i;
        lines();
    }
    void lines()
    {
        const int n = (int)list_.size();
        for (int k = 0; k < kLines; ++k)
        {
            const int i = cursor_ + k - kLines / 2;
            std::string s;
            if (i >= 0 && i < n) s = list_[(size_t)i].dir ? "[" + fitText(list_[(size_t)i].name, 24) + "]" : fitText(list_[(size_t)i].name, 26);
            if (n == 0 && k == kLines / 2) s = at_.empty() ? "(no drives found)" : "(no folders or WAV files)";
            say(k, s);
        }
        say(TPath, (at_.empty() ? std::string("Drives and places") : fitText(at_, 28)) + "  " + std::to_string(n > 0 ? cursor_ + 1 : 0) + "/" + std::to_string(n));
    }
    void loadInto(int slot)
    {
        if (cursor_ < 0 || cursor_ >= (int)list_.size()) return;
        const BrowseEntry e = list_[(size_t)cursor_];
        if (e.dir) { openFolder(e.path, ""); return; }
        const std::string factory = dir_ + "/Content/Samples/";
        setPath(slot, e.path.compare(0, factory.size(), factory) == 0 ? "@" + e.name : e.path);
        say(TStatus, "Slot " + std::to_string(slot + 1) + ": " + fitText(e.name, 20));
    }
    void browse(uint32_t c)
    {
        const int n = (int)list_.size(), slot = slot_.load(std::memory_order_relaxed);
        if ((c & CUp) && cursor_ > 0) { --cursor_; lines(); }
        if ((c & CDown) && cursor_ < n - 1) { ++cursor_; lines(); }
        if ((c & CBack) && !at_.empty())
        {
            const std::string from = at_;
            bool place = false;
            for (const BrowseEntry& pl : listPlaces(dir_)) place = place || pl.path == from;
            const size_t k = from.find_last_of('/');
            openFolder(place || k == std::string::npos || k == 0 ? std::string() : from.substr(0, k), from);
        }
        for (int k = 0; k < kLines; ++k)
            if (c & (uint32_t)(CLine << k))
            {
                const int i = cursor_ + k - kLines / 2;
                if (i < 0 || i >= (int)list_.size()) continue;
                if (i != cursor_) { cursor_ = i; lines(); }
                else if (list_[(size_t)i].dir) openFolder(list_[(size_t)i].path, "");
                break;
            }
        if (c & CLoad) loadInto(slot);
        if (c & CClear) { setPath(slot, ""); say(TStatus, "Slot " + std::to_string(slot + 1) + " cleared"); }
        if (c & CNorm)
        {
            std::string p; bool norm; { std::lock_guard<std::mutex> lk(m_); p = path_[slot]; norm = norm_[slot]; }
            if (!p.empty()) { setPath(slot, p, !norm); say(TStatus, norm ? "Normalize off" : "Normalized"); }
        }
    }
    void writeRecording()
    {
        std::lock_guard<std::mutex> lk(recM_);
        if (recState_.load() != 2) return;
        int slot = -1;
        { std::lock_guard<std::mutex> l2(m_); if (path_[recSlot_].empty()) slot = recSlot_; for (int i = 0; i < kSlots && slot < 0; ++i) if (path_[i].empty()) slot = i; }
        if (slot < 0) { say(TStatus, "No free slot: clear one"); recState_.store(0); return; }
        const std::string drive = driveOf(dir_), folder = (drive.empty() ? dir_ : drive) + "/Tribal Samplez Samples";
        mkdir(folder.c_str(), 0777);
        std::string file;
        for (int i = 1; i < 1000 && file.empty(); ++i)
        {
            char n[32]; std::snprintf(n, sizeof n, "/Resample %03d.wav", i);
            if (!fileExists(folder + n)) file = folder + n;          // an existing file is never written over
        }
        if (!file.empty() && writeWav(file, rec_[0].data(), rec_[1].data(), recLen_, recRate_))
        {
            setPath(slot, file);
            say(TStatus, "Saved: slot " + std::to_string(slot + 1) + ", " + stem(file));
        }
        else say(TStatus, "Could not write the file");
        recState_.store(0);
    }
    static bool writeWav(const std::string& file, const float* l, const float* r, int n, int rate)
    {
        std::FILE* f = std::fopen(file.c_str(), "wb");
        if (!f) return false;
        auto w4 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
        auto w2 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
        const uint32_t bytes = (uint32_t)n * 8;
        std::fwrite("RIFF", 1, 4, f); w4(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f); w4(16); w2(3); w2(2); w4((uint32_t)rate); w4((uint32_t)rate * 8); w2(8); w2(32);
        std::fwrite("data", 1, 4, f); w4(bytes);
        std::vector<float> b(8192);
        for (int at = 0; at < n; at += 4096)
        {
            const int k = std::min(4096, n - at);
            for (int i = 0; i < k; ++i) { b[(size_t)(2 * i)] = l[at + i]; b[(size_t)(2 * i + 1)] = r[at + i]; }
            std::fwrite(b.data(), 8, (size_t)k, f);
        }
        return std::fclose(f) == 0;
    }

    std::string dir_ = ".";
    gcbanks::Shelf shelf_{ gcbanks::wav };                 // look() and find() on the file thread (and in folder())
    std::atomic<int> bankAsk_{-1};
    std::atomic<uint32_t> bankAt_{0};
    mutable std::mutex m_;                                  // paths, texts
    std::string path_[kSlots], text_[kTexts];
    bool norm_[kSlots] = {}, missing_[kSlots] = {};
    uint32_t want_[kSlots] = {}, got_[kSlots] = {};
    std::shared_ptr<const Sample> have_[kSlots];
    std::string key_[kSlots];
    std::atomic<Set*> pending_{nullptr}, retired_{nullptr};
    Set* playing_ = nullptr;
    Set* old_ = nullptr;
    std::atomic<uint32_t> commands_{0};
    std::atomic<int> slot_{0}, serial_{0}, recState_{0};
    std::atomic<bool> ready_{false};
    std::mutex recM_, wakeM_;
    std::condition_variable wake_;
    std::thread thread_;
    bool quit_ = false, listed_ = false;
    std::vector<float> rec_[2];
    int recLen_ = 0, recSlot_ = 0, recRate_ = 44100;
    std::vector<BrowseEntry> list_;
    std::string at_;
    int cursor_ = 0;
};

}  // namespace ts
