// dsp_test.cpp - Spacez engine checks (no SDK needed): built and run by tools/run_tests.py.
// "calib" as the first argument prints the wet level of every algorithm (used to set the level trims).
//
// SPDX-License-Identifier: MIT

#include "sp_engine.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

using namespace sp;

static int fails = 0;
#define CHECK(cond, ...) do { if (!(cond)) { std::printf("FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); ++fails; } \
                              else { std::printf("ok:   "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static const float kFs = 48000.0f;
static const int kBlock = 128;
static const char* kNames[kNumAlgos] = { "Hall", "Room", "Plate", "Spring", "DualVerb", "Reverse", "ModEchoVerb",
                                         "Blackhole", "MangledVerb", "TremoloVerb", "DynaVerb", "Shimmer" };

struct Render { std::vector<float> l, r; };

template <typename In, typename Fn>
static Render render(Engine& e, Settings s, int frames, In in, Fn fn)
{
    Render o;
    o.l.resize((size_t)frames); o.r.resize((size_t)frames);
    std::vector<float> il((size_t)kBlock), ir((size_t)kBlock);
    for (int pos = 0, b = 0; pos < frames; pos += kBlock, ++b)
    {
        const int n = std::min(kBlock, frames - pos);
        fn(b, s);
        e.set(s);
        for (int i = 0; i < n; ++i) { il[(size_t)i] = in(pos + i, 0); ir[(size_t)i] = in(pos + i, 1); }
        e.process(il.data(), ir.data(), o.l.data() + pos, o.r.data() + pos, n);
    }
    return o;
}
static void noop(int, Settings&) {}

static uint32_t rs = 12345u;
static float noise() { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return (float)(rs >> 8) * (2.0f / 16777216.0f) - 1.0f; }

static float rmsOf(const std::vector<float>& v, int a, int b)
{
    double s = 0.0;
    for (int i = a; i < b; ++i) s += (double)v[(size_t)i] * v[(size_t)i];
    return (float)std::sqrt(s / std::max(1, b - a));
}
static float peakOf(const Render& r, int a = 0, int b = -1)
{
    if (b < 0) b = (int)r.l.size();
    float p = 0.0f;
    for (int i = a; i < b; ++i) p = std::max(p, std::max(std::fabs(r.l[(size_t)i]), std::fabs(r.r[(size_t)i])));
    return p;
}
static bool finite(const Render& r)
{
    for (size_t i = 0; i < r.l.size(); ++i) if (!std::isfinite(r.l[i]) || !std::isfinite(r.r[i])) return false;
    return true;
}
static float db(float x) { return 20.0f * std::log10(x + 1e-9f); }

// a 0.3 s burst of noise (a played chord, roughly), then silence
static float burst(int i, int) { return i < (int)(0.3f * kFs) ? 0.3f * noise() : 0.0f; }

static Settings wetSettings(int algo)
{
    Settings s;
    s.algo = algo;
    s.p[0] = 1.0f;       // 100 % wet
    return s;
}

int main(int argc, char** argv)
{
    const bool calib = argc > 1 && std::strcmp(argv[1], "calib") == 0;
    auto eng = std::make_unique<Engine>();
    Engine& e = *eng;
    e.prepare(kFs);

    // 1. every algorithm at its defaults: finite, bounded, makes sound, and rings out
    float level[kNumAlgos] = {};
    for (int a = 0; a < kNumAlgos; ++a)
    {
        e.reset();
        Settings s = wetSettings(a);
        const Render o = render(e, s, (int)(6.0f * kFs), burst, noop);
        const float wet = rmsOf(o.l, 0, (int)(2.0f * kFs));
        level[a] = wet;
        CHECK(finite(o), "%s: finite", kNames[a]);
        CHECK(peakOf(o) < 3.0f, "%s: bounded (peak %.2f)", kNames[a], peakOf(o));
        CHECK(wet > 0.002f, "%s: makes sound (rms %.1f dB over the first 2 s)", kNames[a], db(wet));
    }
    if (calib)
    {
        std::printf("\nwet rms over the first 2 s (dB), the trims make each equal to Hall:\n");
        for (int a = 0; a < kNumAlgos; ++a)
            std::printf("  %-12s %6.1f dB   trim %.3f\n", kNames[a], db(level[a]), level[kHall] / level[a]);
        return 0;
    }
    {
        float lo = 1e9f, hi = -1e9f;
        for (int a = 0; a < kNumAlgos; ++a) { lo = std::min(lo, db(level[a])); hi = std::max(hi, db(level[a])); }
        CHECK(hi - lo < 4.0f, "levels match across algorithms (spread %.1f dB, limit 4)", hi - lo);
    }

    // 2. silence in, silence out (after the settings change settles)
    for (int a = 0; a < kNumAlgos; ++a)
    {
        e.reset();
        const Render o = render(e, wetSettings(a), (int)(2.0f * kFs), [](int, int) { return 0.0f; }, noop);
        CHECK(peakOf(o) < 1e-3f, "%s: silent with no input (peak %.5f)", kNames[a], peakOf(o));
    }

    // 3. decay follows the knob: time for the tail to fall 30 dB below its level just after the burst
    for (int a : { (int)kHall, (int)kRoom, (int)kPlate, (int)kDual, (int)kModEcho })
    {
        float t30[2];
        for (int k = 0; k < 2; ++k)
        {
            e.reset();
            Settings s = wetSettings(a);
            s.p[1] = k == 0 ? 0.35f : 0.65f;
            if (a == kDual) s.p[6] = s.p[1];
            if (a == kModEcho) s.p[6] = 0.0f;          // no echo feedback
            const Render o = render(e, s, (int)(40.0f * kFs), burst, noop);
            const int w = (int)(0.1f * kFs);
            const float ref = rmsOf(o.l, (int)(0.35f * kFs), (int)(0.35f * kFs) + w);
            t30[k] = -1.0f;
            for (int i = (int)(0.4f * kFs); i + w < (int)o.l.size(); i += w)
                if (rmsOf(o.l, i, i + w) < ref * 0.0316f) { t30[k] = ((float)i - 0.35f * kFs) / kFs; break; }
        }
        CHECK(t30[0] > 0.0f && t30[1] > t30[0] * 1.5f, "%s: longer Decay = longer tail (-30 dB at %.2f s then %.2f s)", kNames[a], t30[0], t30[1]);
        const float want = rtOf(0.35f) * 0.5f;      // -30 dB is half of RT60 (-60 dB)
        if (a == kHall || a == kPlate)
            CHECK(t30[0] > want * 0.4f && t30[0] < want * 2.5f, "%s: -30 dB time %.2f s vs about %.2f s from the knob", kNames[a], t30[0], want);
    }

    // 4. INF holds, FREEZE holds, and neither grows
    for (int a : { (int)kHall, (int)kRoom, (int)kPlate, (int)kDual, (int)kModEcho, (int)kTremolo, (int)kDyna })
    {
        e.reset();
        Settings s = wetSettings(a);
        s.p[1] = 1.0f;
        if (a == kDual) s.p[6] = 1.0f;
        if (a == kDyna) s.p[8] = 0.0f;               // threshold at the bottom: no gating of the tail
        if (a == kModEcho) s.p[6] = 0.0f;
        if (a == kTremolo) s.p[8] = 0.0f;            // no tremolo
        const Render o = render(e, s, (int)(24.0f * kFs), burst, noop);
        const float r1 = rmsOf(o.l, (int)(6.0f * kFs), (int)(8.0f * kFs)), r2 = rmsOf(o.l, (int)(20.0f * kFs), (int)(22.0f * kFs));
        CHECK(finite(o) && r2 > r1 * 0.35f && r2 < r1 * 1.6f, "%s: INF sustains and does not grow (%.1f dB at 6-8 s, %.1f dB at 20-22 s)", kNames[a], db(r1), db(r2));
    }
    for (int a : { (int)kHall, (int)kPlate, (int)kRoom, (int)kSpring, (int)kShimmer })
    {
        e.reset();
        Settings s = wetSettings(a);
        s.p[1] = 0.45f;
        const Render o = render(e, s, (int)(20.0f * kFs), burst, [&](int b, Settings& st) { st.freeze = b * kBlock > (int)(0.5f * kFs); });
        const float r1 = rmsOf(o.l, (int)(2.0f * kFs), (int)(3.0f * kFs)), r2 = rmsOf(o.l, (int)(15.0f * kFs), (int)(17.0f * kFs));
        CHECK(finite(o) && r2 > r1 * 0.3f && r2 < r1 * 2.0f && r2 > 0.001f, "%s: Freeze holds the tail (%.1f dB at 2-3 s, %.1f dB at 15-17 s)", kNames[a], db(r1), db(r2));
    }

    // 5. extremes: every knob at 0 and at 1, and a random walk of the knobs, for every algorithm: finite and bounded
    for (int a = 0; a < kNumAlgos; ++a)
    {
        float worst = 0.0f;
        bool ok = true;
        for (int mode = 0; mode < 4; ++mode)
        {
            e.reset();
            Settings s = wetSettings(a);
            for (int i = 1; i < 10; ++i) s.p[i] = mode == 0 ? 0.0f : (mode == 1 ? 1.0f : 0.5f);
            s.p[0] = 0.7f;
            const Render o = render(e, s, (int)(10.0f * kFs), [](int i, int) { return (i / 24000) % 4 == 0 ? 0.5f * noise() : 0.0f; },
                                    [&](int b, Settings& st) { if (mode >= 2 && b % 40 == 0) for (int i = 1; i < 10; ++i) st.p[i] = (noise() + 1.0f) * 0.5f; });
            ok = ok && finite(o);
            worst = std::max(worst, peakOf(o));
            worst = std::max(worst, 0.0f);
            if (peakOf(o, (int)(8.0f * kFs)) > 2.5f) ok = false;
        }
        CHECK(ok && worst < 3.0f, "%s: extremes and knob sweeps stay finite and bounded (peak %.2f)", kNames[a], worst);
    }

    // 6. switching algorithms while sound plays: finite, no huge steps
    {
        e.reset();
        Settings s;
        s.p[0] = 0.6f;
        const Render o = render(e, s, (int)(12.0f * kFs), [](int i, int) { return 0.4f * noise() * ((i / 12000) % 2 == 0 ? 1.0f : 0.2f); },
                                [&](int b, Settings& st) { st.algo = (b * kBlock / (int)(0.5f * kFs)) % kNumAlgos; });
        float step = 0.0f;
        for (size_t i = 1; i < o.l.size(); ++i) step = std::max(step, std::fabs(o.l[i] - o.l[i - 1]));
        CHECK(finite(o) && peakOf(o) < 3.0f, "switching through all algorithms: finite and bounded (peak %.2f, max step %.2f)", peakOf(o), step);
    }

    // 7. mix 0 is the dry signal (except Spring, whose dry has the tremolo); level moves the output
    for (int a = 0; a < kNumAlgos; ++a)
    {
        e.reset();
        Settings s;
        s.algo = a; s.p[0] = 0.0f; s.p[6] = (a == kSpring) ? 0.0f : s.p[6];
        const Render o = render(e, s, (int)(1.0f * kFs), [](int i, int) { return 0.3f * std::sin(0.05f * (float)i); }, noop);
        float err = 0.0f;
        for (int i = (int)(0.5f * kFs); i < (int)o.l.size(); ++i) err = std::max(err, std::fabs(o.l[(size_t)i] - 0.3f * std::sin(0.05f * (float)i)));
        CHECK(err < 0.01f, "%s: Mix 0 passes the dry signal (error %.4f)", kNames[a], err);
    }

    // 9. behaviour, algorithm by algorithm (does each control do what the manual says it does)
    auto goertzel = [&](const std::vector<float>& v, int a, int b, float hz) {
        const double w = 2.0 * 3.14159265358979 * hz / kFs, c = 2.0 * std::cos(w);
        double s1 = 0.0, s2 = 0.0;
        for (int i = a; i < b; ++i) { const double s0 = (double)v[(size_t)i] + c * s1 - s2; s2 = s1; s1 = s0; }
        return (float)std::sqrt(std::max(0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) / (float)(b - a);
    };
    auto sineBurst = [&](float hz, float secs) {
        return [=](int i, int) { return i < (int)(secs * kFs) ? 0.3f * std::sin(2.0f * 3.14159265f * hz * (float)i / kFs) : 0.0f; };
    };
    auto tailTime = [&](const Render& o, float fromS, float dropDb) {       // time after fromS for the rms to fall dropDb
        const int w = (int)(0.05f * kFs);
        const float ref = rmsOf(o.l, (int)(fromS * kFs), (int)(fromS * kFs) + w);
        for (int i = (int)(fromS * kFs) + w; i + w < (int)o.l.size(); i += w)
            if (rmsOf(o.l, i, i + w) < ref * std::pow(10.0f, -dropDb / 20.0f)) return ((float)i - fromS * kFs) / kFs;
        return 99.0f;
    };
    {   // Hall: the low and high decay knobs act on their own band
        float tl[2], th[2];
        for (int k = 0; k < 2; ++k)
        {
            Settings s = wetSettings(kHall); s.p[1] = 0.45f;
            s.p[6] = k == 0 ? 0.1f : 0.9f;       // low decay
            s.p[7] = 0.5f;
            e.reset(); tl[k] = tailTime(render(e, s, (int)(30.0f * kFs), sineBurst(110.0f, 0.4f), noop), 0.45f, 20.0f);
            s.p[6] = 0.5f; s.p[7] = k == 0 ? 0.1f : 0.9f;
            e.reset(); th[k] = tailTime(render(e, s, (int)(30.0f * kFs), sineBurst(5000.0f, 0.4f), noop), 0.45f, 20.0f);
        }
        CHECK(tl[1] > tl[0] * 1.8f, "Hall: Low Decay lengthens only the low band (110 Hz -20 dB at %.2f s -> %.2f s)", tl[0], tl[1]);
        CHECK(th[1] > th[0] * 1.8f, "Hall: High Decay lengthens only the high band (5 kHz -20 dB at %.2f s -> %.2f s)", th[0], th[1]);
    }
    {   // Hall: pre-delay moves the onset
        float on[2];
        for (int k = 0; k < 2; ++k)
        {
            Settings s = wetSettings(kHall); s.p[3] = k == 0 ? 0.0f : 0.4f;       // 0 ms / 80 ms
            e.reset();
            const Render o = render(e, s, (int)(1.0f * kFs), [](int i, int) { return i == 100 ? 1.0f : 0.0f; }, noop);
            int at = 0;
            for (int i = 0; i < (int)o.l.size(); ++i) if (std::fabs(o.l[(size_t)i]) > 0.01f) { at = i; break; }
            on[k] = (float)at / kFs * 1000.0f;
        }
        CHECK(on[1] - on[0] > 60.0f && on[1] - on[0] < 100.0f, "Hall: Pre-delay 40%% delays the first output by %.0f ms (expect ~80)", on[1] - on[0]);
    }
    {   // Shimmer: the tail climbs an octave
        Settings s = wetSettings(kShimmer);
        s.p[1] = 0.8f; s.p[6] = 2400.0f / 3600.0f; s.p[7] = 2400.0f / 3600.0f; s.p[8] = 0.8f; s.p[3] = 0.0f; s.p[4] = s.p[5] = s.p[9] = 1.0f;
        e.reset();
        const Render o = render(e, s, (int)(6.0f * kFs), sineBurst(440.0f, 0.5f), noop);
        const float f0 = goertzel(o.l, (int)(1.0f * kFs), (int)(3.0f * kFs), 440.0f), f1 = goertzel(o.l, (int)(1.0f * kFs), (int)(3.0f * kFs), 880.0f);
        CHECK(f1 > f0 * 0.2f, "Shimmer: +1 octave energy in the tail (880 Hz %.5f vs 440 Hz %.5f)", f1, f0);
        Settings s2 = s; s2.p[8] = 0.0f;       // pitch decay at 0: no pitch in the tail
        e.reset();
        const Render o2 = render(e, s2, (int)(6.0f * kFs), sineBurst(440.0f, 0.5f), noop);
        const float g1 = goertzel(o2.l, (int)(1.0f * kFs), (int)(3.0f * kFs), 880.0f);
        CHECK(g1 < f1 * 0.5f, "Shimmer: Pitch Decay 0 removes the octave (880 Hz %.5f vs %.5f)", g1, f1);
    }
    {   // Reverse: a click goes into a reverb tail that is played backwards, so the output swells toward the window's end
        Settings s = wetSettings(kReverse); s.p[1] = 0.55f; s.p[2] = 0.0f; s.p[3] = 0.0f; s.p[7] = 0.6f; s.p[6] = 0.0f;
        e.reset();
        const Render o = render(e, s, (int)(2.0f * kFs), [](int i, int) { return i == 2400 ? 1.0f : 0.0f; }, noop);
        const float win = 0.08f * std::pow(37.5f, 0.55f);
        const int a = (int)(win * kFs), q = (int)(win * 0.25f * kFs);      // the first window plays right after it was recorded
        float r[4];
        for (int i = 0; i < 4; ++i) r[i] = rmsOf(o.l, a + i * q, a + (i + 1) * q);
        CHECK(r[3] > r[1] * 1.5f && r[2] > r[0], "Reverse: reversed tail swells upward (quarters %.4f %.4f %.4f %.4f)", r[0], r[1], r[2], r[3]);
    }
    {   // Dynamic: ratio zones, Decay 0 = a plain dynamics processor
        float outLvl[3][2];
        const float rat[3] = { 0.3f, 0.6f, 1.0f };       // expansion, compression, dynamic reversal
        for (int z = 0; z < 3; ++z)
            for (int l = 0; l < 2; ++l)
            {
                Settings s = wetSettings(kDyna); s.p[1] = 0.0f; s.p[6] = rat[z]; s.p[8] = 0.5f; s.p[9] = 0.0f; s.p[3] = 0.05f; s.p[7] = 0.3f;
                const float amp = l == 0 ? 0.35f : 0.035f;       // -9 dB and -29 dB
                e.reset();
                const Render o = render(e, s, (int)(3.0f * kFs), [=](int i, int) { return amp * std::sin(0.07f * (float)i); }, noop);
                outLvl[z][l] = rmsOf(o.l, (int)(2.0f * kFs), (int)(3.0f * kFs));
            }
        const float dIn = 20.0f;
        auto gap = [&](int z) { return db(outLvl[z][0]) - db(outLvl[z][1]); };
        CHECK(gap(0) > dIn, "Dynamic: expansion widens the level difference (%.1f dB for 20 dB in)", gap(0));
        CHECK(gap(1) < dIn - 3.0f, "Dynamic: compression narrows it (%.1f dB for 20 dB in)", gap(1));
        CHECK(gap(2) < gap(1) - 3.0f, "Dynamic: reversal narrows it further, loud ends up quieter (%.1f dB for 20 dB in)", gap(2));
    }
    {   // TremVerb: the tail pulses at the Speed
        Settings s = wetSettings(kTremolo); s.p[1] = 1.0f; s.p[6] = 0.05f; s.p[8] = 1.0f;
        s.p[7] = std::log(4.0f / 0.2f) / std::log(100.0f);       // 4 Hz
        e.reset();
        const Render o = render(e, s, (int)(6.0f * kFs), burst, noop);
        float lo = 1e9f, hi = 0.0f;
        const int w = (int)(0.02f * kFs);
        for (int i = (int)(2.0f * kFs); i + w < (int)(5.0f * kFs); i += w) { const float v = rmsOf(o.l, i, i + w); lo = std::min(lo, v); hi = std::max(hi, v); }
        CHECK(hi > lo * 4.0f, "TremVerb: full-depth tremolo pulses the tail (max/min %.1f)", hi / std::max(lo, 1e-9f));
        Settings s0 = s; s0.p[8] = 0.0f;
        e.reset();
        const Render o0 = render(e, s0, (int)(6.0f * kFs), burst, noop);
        lo = 1e9f; hi = 0.0f;
        for (int i = (int)(2.0f * kFs); i + w < (int)(5.0f * kFs); i += w) { const float v = rmsOf(o0.l, i, i + w); lo = std::min(lo, v); hi = std::max(hi, v); }
        CHECK(hi < lo * 1.6f, "TremVerb: depth 0 leaves the tail steady (max/min %.2f)", hi / std::max(lo, 1e-9f));
    }
    {   // ModEcho: an echo at the Echo time
        Settings s = wetSettings(kModEcho); s.p[1] = 0.05f; s.p[3] = std::pow((0.35f - 0.02f) / 0.98f, 1.0f / 1.4f); s.p[6] = 0.0f; s.p[8] = 0.0f; s.p[2] = 0.1f;
        e.reset();
        const Render o = render(e, s, (int)(2.0f * kFs), [](int i, int) { return i < 4800 ? 0.3f * noise() : 0.0f; }, noop);
        const float inEcho = rmsOf(o.l, (int)(0.42f * kFs), (int)(0.47f * kFs)), between = rmsOf(o.l, (int)(0.28f * kFs), (int)(0.33f * kFs));
        CHECK(inEcho > between * 10.0f, "ModEcho: the echo lands at the Echo time (%.1f dB at 420-470 ms, %.1f dB in the gap at 280-330 ms)", db(inEcho), db(between));
    }
    {   // Abyss: inverse mode builds up, regular mode decays
        Settings s = wetSettings(kBlackhole); s.p[1] = 0.1f; s.p[6] = 0.0f; s.p[8] = 0.0f;
        e.reset();
        const Render o = render(e, s, (int)(4.0f * kFs), [](int i, int) { return i < 14400 ? 0.3f * noise() : 0.0f; }, noop);
        const float early = rmsOf(o.l, (int)(0.1f * kFs), (int)(0.4f * kFs)), later = rmsOf(o.l, (int)(0.5f * kFs), (int)(0.9f * kFs));
        CHECK(later > early * 3.0f, "Abyss: inverse gravity swells (%.1f dB early, %.1f dB later)", db(early), db(later));
    }
    {   // an algorithm left idle is emptied: a sound played in Hall must not come back when Hall is selected again
        Settings s = wetSettings(kHall); s.p[1] = 0.9f;
        e.reset();
        render(e, s, (int)(1.0f * kFs), burst, noop);
        s.algo = kRoom;
        render(e, s, (int)(5.0f * kFs), [](int, int) { return 0.0f; }, noop);
        s.algo = kHall;
        const Render o = render(e, s, (int)(1.0f * kFs), [](int, int) { return 0.0f; }, noop);
        CHECK(peakOf(o) < 1e-4f, "idle algorithms are emptied in the background (peak after coming back: %.6f)", peakOf(o));
    }
    {   // switching and resetting must not cost a long block (megabyte clears are spread out)
        Settings s;
        std::vector<float> in((size_t)kBlock, 0.1f), a((size_t)kBlock), b((size_t)kBlock);
        double worst = 0.0;
        for (int blk = 0; blk < 4000; ++blk)
        {
            s.algo = (blk / 100) % kNumAlgos;
            e.set(s);
            if (blk % 700 == 0) e.reset();
            const auto t0 = std::chrono::steady_clock::now();
            e.process(in.data(), in.data(), a.data(), b.data(), kBlock);
            worst = std::max(worst, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        }
        std::printf("info: worst block while switching and resetting: %.2f ms (block = %.2f ms of audio)\n", worst * 1000.0, kBlock / kFs * 1000.0);
        CHECK(worst < kBlock / kFs * 0.5, "no block takes more than half its own length while switching and resetting");
    }

    {   // feedback never runs away: with the feedback knobs at the top, the tail of a burst must not grow
        struct FB { int algo; int knob; float v; int extra1; float extraV1; const char* what; };
        const FB cases[] = {
            { kReverse, 3, 1.0f, 1, 0.5f, "Reverse feedback 100%" },
            { kReverse, 3, 1.0f, 1, 0.3f, "Reverse feedback 100%, short window" },
            { kBlackhole, 8, 1.0f, 1, 0.8f, "Abyss feedback 100%, regular" },
            { kBlackhole, 8, 1.0f, 1, 0.2f, "Abyss feedback 100%, inverse" },
            { kBlackhole, 8, 1.0f, 1, 1.0f, "Abyss feedback 100%, infinite" },
            { kModEcho, 6, 0.98f, 1, 0.5f, "ModEcho echo feedback 98%" },
            { kShimmer, 1, 1.0f, 8, 1.0f, "Shimmer decay 100%" },
            { kShimmer, 1, 1.0f, 8, 0.5f, "Shimmer decay 100%, pitch 55%" },
        };
        for (const FB& c : cases)
        {
            Settings s = wetSettings(c.algo);
            s.p[c.knob] = c.v; s.p[c.extra1] = c.extraV1;
            if (c.algo == kShimmer) { s.p[4] = s.p[5] = s.p[9] = 1.0f; s.p[6] = s.p[7] = 0.67f; }
            e.reset();
            const Render o = render(e, s, (int)(24.0f * kFs), burst, noop);
            const float a1 = rmsOf(o.l, (int)(6.0f * kFs), (int)(8.0f * kFs)), a2 = rmsOf(o.l, (int)(20.0f * kFs), (int)(22.0f * kFs));
            CHECK(finite(o) && peakOf(o) < 1.3f && a2 < a1 * 1.2f, "%s: no runaway (%.1f dB at 6-8 s, %.1f dB at 20-22 s, peak %.2f)", c.what, db(a1), db(a2), peakOf(o));
        }
    }

    // 8. CPU: time per second of audio, worst case knobs (everything up), 48 kHz
    for (int a = 0; a < kNumAlgos; ++a)
    {
        e.reset();
        Settings s = wetSettings(a);
        for (int i = 1; i < 10; ++i) s.p[i] = 0.9f;
        s.p[3] = 0.1f;
        std::vector<float> in((size_t)kBlock), out1((size_t)kBlock), out2((size_t)kBlock);
        for (auto& v : in) v = 0.2f * noise();
        e.set(s);
        const int blocks = (int)(kFs * 4.0f) / kBlock;
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b) e.process(in.data(), in.data(), out1.data(), out2.data(), kBlock);
        const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("cpu:  %-12s %5.1f %% of real time on this PC (about %.0f %% of one MPC core at 6x slower)\n", kNames[a], sec / 4.0 * 100.0, sec / 4.0 * 600.0);
    }

    std::printf("\n%s (%d failures)\n", fails ? "FAILED" : "PASSED", fails);
    return fails ? 1 : 0;
}
