// timing.h - Swing, Roll types and pattern changes, measured on the rendered audio, with the MPC transport and with the plugin's own clock.
// Included by probe.cpp, which gives: tSetup(r) (blank pattern, part P1 = a short click), tLen(r, len) (every part), tStep(r, step, roll), tOn(r).
struct TGrid { int len, scale, swing; };
static double tBeats(int scale) { return scale == 0 ? 0.25 : scale == 1 ? 0.125 : scale == 2 ? 1.0 / 3 : 1.0 / 6; }
static int tPlayed(int len, int scale) { const int spb = scale >= 2 ? 12 : 16, bars = (len + 15) / 16; return (bars - 1) * spb + std::min(spb, len - 16 * (bars - 1)); }
static int tIndex(int n, int scale) { const int spb = scale >= 2 ? 12 : 16; return n / spb * 16 + n % spb; }
static double tAt(long n, int swing) { return (double)n + ((n & 1) ? (swing - 50) * 0.02 : 0); }           // the formula: the off step lands at 2 x swing % of the pair
// where each click starts: louder than 0.01 after 100 quiet samples, in seconds
static std::vector<double> tHits(const Buf& b, double th = 0.01)
{
    std::vector<double> t; size_t still = 1000;
    for (size_t i = 0; i < b.size(); ++i) { if (std::fabs(b[i]) > th) { if (still > 100) t.push_back((double)i / 44100); still = 0; } else ++still; }
    return t;
}
// the worst difference in ms, the first hit's start time taken as the click's own delay; 999 = a hit lost or doubled
static double tWorst(const std::vector<double>& got, const std::vector<double>& want, const char* what)
{
    if (got.size() != want.size()) { std::printf("  %s: %zu hits, %zu wanted\n", what, got.size(), want.size()); return 999; }
    if (got.empty()) return 999;
    const double lead = got[0] - want[0]; double worst = std::fabs(lead) > 0.002 ? std::fabs(lead) * 1000 : 0;
    for (size_t i = 0; i < got.size(); ++i) worst = std::max(worst, std::fabs(got[i] - lead - want[i]) * 1000);
    if (std::getenv("TG_VERBOSE") && worst > 0.1) { std::printf("  %s: worst %.3f ms;", what, worst); for (size_t i = 0; i < got.size(); ++i) if (std::fabs(got[i] - lead - want[i]) > 0.0001) { std::printf(" hit %zu at %.4f want %.4f", i, got[i], want[i]); break; } std::printf("\n"); }
    return worst;
}
static void tStart(Rig& r, double bpm, bool host)
{
    r.bpm = bpm; r.put(p_tempo, host ? 19.0f : (float)bpm); r.run(0.05); r.clear(); r.ppq = 0;
    if (host) r.playing = true; else r.put(p_play, 1);
}
static const double kTempos[3] = {80, 120, 160};

static void tSwing()
{
    for (bool host : {false, true})
    {
        double worst[3] = {0, 0, 0};
        const int sw[3] = {50, 62, 75};
        for (int s = 0; s < 3; ++s)
            for (double bpm : kTempos)
            {
                Rig r; tSetup(r); tLen(r, 16); r.put(p_swing, (float)sw[s]); for (int i = 0; i < 16; ++i) tStep(r, i, 0);
                tStart(r, bpm, host);
                const double step = 0.25 * 60 / bpm;
                r.run(32 * step - 0.004);
                std::vector<double> want; for (int n = 0; n < 32; ++n) want.push_back(tAt(n, sw[s]) * step);
                worst[s] = std::max(worst[s], tWorst(tHits(r.L), want, "swing"));
            }
        char t[200]; std::snprintf(t, sizeof t, "swing 50/62/75 %% at 80/120/160 bpm, %s: worst %.3f / %.3f / %.3f ms", host ? "MPC transport" : "own clock", worst[0], worst[1], worst[2]);
        checkT(worst[0] < 0.1 && worst[1] < 0.1 && worst[2] < 0.1, t);
    }
}

static void tRolls()
{
    const int steps[6] = {0, 1, 4, 5, 9, 15};
    for (bool host : {false, true})
    {
        double worst[3] = {0, 0, 0};
        for (int type = 0; type < 3; ++type)
            for (int sw : {50, 62, 75})
                for (double bpm : kTempos)
                {
                    Rig r; tSetup(r); tLen(r, 16); r.put(p_swing, (float)sw); r.put(p_rtype, (float)type); tRollOn(r); for (int i : steps) tStep(r, i, 0);
                    tStart(r, bpm, host);
                    const double step = 0.25 * 60 / bpm;
                    r.run(32 * step - 0.002);
                    std::vector<double> want;
                    for (int loop = 0; loop < 2; ++loop)
                        for (int i : steps) { const long n = loop * 16 + i; const double a = tAt(n, sw), span = tAt(n + 1, sw) - a; for (int k = 0; k < type + 2; ++k) want.push_back((a + k * span / (type + 2)) * step); }
                    worst[type] = std::max(worst[type], tWorst(tHits(r.L), want, "roll"));
                }
        char t[200]; std::snprintf(t, sizeof t, "roll 2/3/4 (also swung 62, 75), %s: count exact, spacing worst %.3f / %.3f / %.3f ms", host ? "MPC transport" : "own clock", worst[0], worst[1], worst[2]);
        checkT(worst[0] < 0.1 && worst[1] < 0.1 && worst[2] < 0.1, t);
    }
}

// two patterns: A has a click on every step and a roll of four on its last one, B clicks on its steps 1, 2, 3 and 6
static void tTwo(Rig& r, const TGrid& a, const TGrid& b)
{
    tSetup(r);
    r.put(p_pattern, 2); r.run(0.05); tSetup2(r); tLen(r, b.len); r.put(p_scale, (float)b.scale); r.put(p_swing, (float)b.swing); r.run(0.05);
    for (int i : {0, 1, 2, 5}) tStep(r, i, 0);
    r.put(p_pattern, 1); r.run(0.05); tSetup2(r); tLen(r, a.len); r.put(p_scale, (float)a.scale); r.put(p_swing, (float)a.swing); r.run(0.05);
    const int na = tPlayed(a.len, a.scale);
    for (int n = 0; n < na; ++n) tStep(r, tIndex(n, a.scale), n == na - 1 ? 3 : 0);
}
static void tChange()
{
    const TGrid cases[][2] = {{{16, 0, 50}, {16, 0, 50}}, {{16, 0, 75}, {32, 0, 62}}, {{16, 0, 62}, {12, 2, 50}}, {{32, 1, 50}, {16, 0, 75}}, {{15, 0, 75}, {16, 3, 50}}, {{64, 0, 50}, {5, 1, 62}}};
    for (bool host : {false, true})
    {
        double worst = 0; bool there = true; int runs = 0;
        for (auto& c : cases)
            for (double bpm : kTempos)
                for (int late = 0; late < 2; ++late)          // asked for in the middle of the pattern, and 4 ms before its end
                {
                    const TGrid a = c[0], b = c[1];
                    Rig r; tTwo(r, a, b);
                    const int na = tPlayed(a.len, a.scale), nb = tPlayed(b.len, b.scale);
                    const double sa = tBeats(a.scale) * 60 / bpm, sb = tBeats(b.scale) * 60 / bpm, ta = na * sa, total = ta + 2 * nb * sb - 0.004;
                    tStart(r, bpm, host);
                    r.run(late ? ta - 0.004 : ta * 0.4); r.put(p_pattern, 2); r.run(total - (double)r.L.size() / 44100);
                    std::vector<double> want;
                    for (int n = 0; n < na; ++n)
                    {
                        const double x = tAt(n, a.swing);
                        if (n < na - 1) want.push_back(x * sa);
                        else { const double span = std::min(tAt(n + 1, a.swing), (double)na) - x; for (int k = 0; k < 4; ++k) want.push_back((x + k * span / 4) * sa); }
                    }
                    for (long n = 0; n < 2 * nb; ++n) { const long i = n % nb; if (i == 0 || i == 1 || i == 2 || i == 5) if (ta + tAt(n, b.swing) * sb < total) want.push_back(ta + tAt(n, b.swing) * sb); }
                    std::sort(want.begin(), want.end());
                    char what[96]; std::snprintf(what, sizeof what, "change %d/%d/%d to %d/%d/%d at %.0f bpm%s", a.len, a.scale, a.swing, b.len, b.scale, b.swing, bpm, late ? ", late" : "");
                    worst = std::max(worst, tWorst(tHits(r.L), want, what)); there = there && r.p->cur_ == 1; ++runs;
                }
        char t[220]; std::snprintf(t, sizeof t, "pattern change while playing, %s: %d runs, no hit lost or doubled, the new one on time, worst %.3f ms", host ? "MPC transport" : "own clock", runs, worst);
        checkT(worst < 0.1 && there, t);
    }
}
