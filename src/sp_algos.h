// sp_algos.h - the twelve Spacez algorithms (the Eventide Space's twelve, built from the H9000 manual's description).
//
// SPDX-License-Identifier: MIT
//
// Every algorithm has ten knobs p[0..9] (0..1). p[0] is MIX (handled by the engine); p[1..9] follow the order of the
// manual's control list for that algorithm (see sp_params.h for the names). Each algorithm returns its 100 % wet signal
// (and may replace the dry signal, as the Spring's tremolo does). `trim` levels them against each other.
//
// Flow summary (details above each struct):
//   Hall      pre-delay - diffusers - 3-band FDN (decay per band) - 3 band levels
//   Room      pre-delay - early-reflection taps + diffusers - small FDN - shelving EQ
//   Plate     pre-delay - tone - Dattorro plate (size, damping, distance, diffusion)
//   Spring    tube tremolo - 1..3 dispersive spring lines per side - resonance
//   DualVerb  two FDN reverbs A and B, each with decay, pre-delay and tone, blended
//   Reverse   reverb - record window - play it backwards - forward reverb, feedback, late dry
//   ModEcho   infinite reverb - sweep / flange / chorus - feedback echo - shelves
//   Blackhole huge FDN, regular or inverse decay (growing tap build-up), feedback around everything
//   Mangled   FDN - 3-band EQ - two kinds of distortion - wobble detune
//   Tremolo   big reverb - tremolo (10 shapes incl. envelope and ADSR)
//   Dyna      reverb - Omnipressor-style dynamics (gate ... reversal), sidechain mix
//   Shimmer   FDN with two pitch shifters in the feedback path, band decays, pitch freeze
//
// Realtime: all buffers are allocated in alloc() (sized for 96 kHz). No allocation or I/O in process().

#pragma once

#include "sp_core.h"

namespace sp {

struct Knobs
{
    float p[10] = {};
    bool freeze = false;
};

constexpr int kNumAlgos = 12;
enum { kHall, kRoom, kPlate, kSpring, kDual, kReverse, kModEcho, kBlackhole, kMangled, kTremolo, kDyna, kShimmer };

// RT60 from the Decay knob: 0.15 s .. 30 s, infinite at the top.
inline float rtOf(float x) { return x >= 0.99f ? 0.0f : 0.15f * std::pow(200.0f, x / 0.99f); }
inline float preMs(float x) { return 500.0f * x * x; }
inline float levelOf(float x) { return x < 0.01f ? 0.0f : dbToGain((x - 0.5f) * 40.0f); }       // 0 = off, 0.5 = flat, +-20 dB
inline float shelfDb(float x) { return (x - 0.5f) * 30.0f; }                                 // +-15 dB

struct Algo
{
    float fs = 48000.0f;
    float trim = 1.0f;
    float dryL = 0.0f, dryR = 0.0f;
    bool replacesDry = false;
    float inG = 1.0f, inT = 1.0f, inA = 0.01f;     // input gate (freeze)
    std::vector<Line*> mem_;                       // every big buffer, for clearing an idle algorithm a little at a time
    size_t memAt_ = 0;
    virtual ~Algo() {}
    void add(Line& l) { mem_.push_back(&l); }
    void add(Ap& a) { a.lines(mem_); }
    void add(Pre& p) { p.lines(mem_); }
    void add(Tank& t) { t.lines(mem_); }
    void add(Shifter& s) { s.lines(mem_); }
    // Clears a slice of the buffers; true when all are clean.
    virtual bool cleanSome()
    {
        for (int i = 0; i < 2 && memAt_ < mem_.size(); ++i)
            if (mem_[memAt_]->clearSome(4096)) ++memAt_;
        if (memAt_ < mem_.size()) return false;
        memAt_ = 0;
        return true;
    }
    virtual void alloc() = 0;
    virtual void prepare(float sampleRate) = 0;
    virtual void clear() = 0;
    virtual void control(const Knobs& k, int n) = 0;
    virtual void process(float inL, float inR, float& wL, float& wR) = 0;
    void base(float sampleRate) { fs = sampleRate; inA = lpCoef(40.0f, fs); inG = inT = 1.0f; }
    void gateTo(bool closed) { inT = closed ? 0.0f : 1.0f; }
    float gate() { inG += inA * (inT - inG); return inG; }
};

namespace tbl {
static const float hall[8] = { 31.3f, 37.9f, 43.1f, 47.3f, 53.9f, 61.7f, 71.3f, 79.9f };
static const float room[8] = { 7.1f, 9.3f, 11.7f, 13.9f, 17.3f, 19.7f, 23.3f, 27.1f };
static const float dualA[8] = { 33.7f, 39.1f, 44.9f, 52.3f, 58.1f, 64.7f, 73.9f, 83.3f };
static const float dualB[8] = { 17.9f, 21.3f, 25.7f, 29.9f, 34.3f, 38.9f, 44.3f, 49.7f };
static const float big[8] = { 61.7f, 72.3f, 83.9f, 97.1f, 109.7f, 123.1f, 139.3f, 151.7f };
static const float mangled[8] = { 13.1f, 19.7f, 23.3f, 31.9f, 41.3f, 47.9f, 59.9f, 67.1f };
static const float echoVerb[8] = { 41.3f, 49.7f, 57.1f, 66.3f, 74.9f, 85.7f, 93.1f, 103.7f };
static const float shim[8] = { 37.3f, 43.9f, 51.1f, 57.7f, 63.1f, 69.7f, 77.9f, 86.3f };
static const bool modAll[8] = { true, true, true, true, true, true, true, true };
static const bool modHalf[8] = { false, true, false, true, true, false, true, false };
static const float rates[8] = { 0.31f, 0.53f, 0.41f, 0.67f, 0.89f, 0.37f, 0.71f, 0.29f };
}   // namespace tbl

// ------------------------------------------------------------------------------------------------------------------
// 1. HALL: pre-delay, 4 diffusers per side, FDN with independent low / mid / high decay and band levels.
//    p: 1 decay, 2 size, 3 pre-delay, 4 low level, 5 high level, 6 low decay, 7 high decay, 8 modulation, 9 mid level
// ------------------------------------------------------------------------------------------------------------------
struct Hall : Algo
{
    Hall() { trim = 1.00f; }
    Pre pre;
    Ap difL[4], difR[4];
    Tank tk;
    Bands3 out;
    void alloc() override
    {
        pre.alloc((int)(0.52 * kMaxFs));
        for (auto& a : difL) a.alloc((int)(0.016 * kMaxFs));
        for (auto& a : difR) a.alloc((int)(0.016 * kMaxFs));
        tk.alloc((int)(0.0805 * 1.8 * kMaxFs) + 64);
        add(pre); for (auto& a : difL) add(a); for (auto& a : difR) add(a); add(tk);
    }
    void prepare(float sampleRate) override
    {
        base(sampleRate); pre.prepare(fs);
        tk.setup(tbl::hall, tbl::modHalf, tbl::rates, fs);
        static const float dl[4] = { 4.71f, 3.59f, 12.73f, 9.31f }, dr[4] = { 4.97f, 3.37f, 11.87f, 9.97f };
        for (int i = 0; i < 4; ++i)
        {
            difL[i].set(dl[i] * 0.001f * fs, i < 2 ? 0.72f : 0.62f);
            difR[i].set(dr[i] * 0.001f * fs, i < 2 ? 0.72f : 0.62f);
        }
        out.setup(300.0f, 1500.0f, fs);
    }
    void clear() override { pre.clear(); for (auto& a : difL) a.clear(); for (auto& a : difR) a.clear(); tk.clear(); out.clear(); }
    void control(const Knobs& k, int n) override
    {
        pre.setMs(preMs(k.p[3]), fs); pre.ctl();
        const float loR = std::pow(6.0f, (k.p[6] - 0.5f) * 2.0f), hiR = std::pow(6.0f, (k.p[7] - 0.5f) * 2.0f);
        tk.control(0.45f + 1.1f * k.p[2], rtOf(k.p[1]), loR, hiR, 300.0f, 1500.0f, k.p[8] * 0.0035f * fs, n, k.freeze);
        out.gl = levelOf(k.p[4]); out.gh = levelOf(k.p[5]); out.gm = levelOf(k.p[9]);
        gateTo(k.freeze);
    }
    void process(float inL, float inR, float& wL, float& wR) override
    {
        const float g = gate() * 0.5f;
        float l = inL * g, r = inR * g;
        pre.run(l, r);
        for (auto& a : difL) l = a.run(l);
        for (auto& a : difR) r = a.run(r);
        float oL, oR;
        tk.process(l, r, oL, oR);
        wL = out.run(0, 1.8f * oL + 0.4f * l) * trim;
        wR = out.run(1, 1.8f * oR + 0.4f * r) * trim;
    }
};

// ------------------------------------------------------------------------------------------------------------------
// 2. ROOM: early-reflection taps (scaled by size) beside a small, dense FDN; shelving EQ with a movable high corner.
//    p: 1 decay, 2 size, 3 pre-delay, 4 low shelf, 5 high shelf, 6 early/late, 7 diffusion, 8 modulation, 9 high corner
// ------------------------------------------------------------------------------------------------------------------
struct Room : Algo
{
    Room() { trim = 0.50f; }
    Pre pre;
    Line er[2];
    Ap difL[3], difR[3];
    Tank tk;
    ShelfPair eq;
    float scale = 1.0f, earlyG = 1.0f, lateG = 1.0f;
    void alloc() override
    {
        pre.alloc((int)(0.52 * kMaxFs));
        er[0].alloc((int)(0.1 * kMaxFs)); er[1].alloc((int)(0.1 * kMaxFs));
        for (auto& a : difL) a.alloc((int)(0.012 * kMaxFs));
        for (auto& a : difR) a.alloc((int)(0.012 * kMaxFs));
        tk.alloc((int)(0.0272 * 1.8 * kMaxFs) + 64);
        add(pre); add(er[0]); add(er[1]); for (auto& a : difL) add(a); for (auto& a : difR) add(a); add(tk);
    }
    void prepare(float sampleRate) override
    {
        base(sampleRate); pre.prepare(fs);
        tk.setup(tbl::room, tbl::modHalf, tbl::rates, fs);
        static const float dl[3] = { 2.71f, 4.13f, 6.29f }, dr[3] = { 2.93f, 4.51f, 6.01f };
        for (int i = 0; i < 3; ++i) { difL[i].set(dl[i] * 0.001f * fs, 0.6f); difR[i].set(dr[i] * 0.001f * fs, 0.6f); }
        eq.lastLo = 1e9f;
    }
    void clear() override { pre.clear(); er[0].clear(); er[1].clear(); for (auto& a : difL) a.clear(); for (auto& a : difR) a.clear(); tk.clear(); eq.clear(); }
    void control(const Knobs& k, int n) override
    {
        pre.setMs(preMs(k.p[3]), fs); pre.ctl();
        scale = 0.3f + 1.0f * k.p[2];
        const float dg = 0.2f + 0.55f * k.p[7];
        for (int i = 0; i < 3; ++i) { difL[i].g = dg; difR[i].g = dg; }
        tk.control(0.35f + 1.2f * k.p[2], rtOf(k.p[1]), 1.0f, 0.7f, 350.0f, 3000.0f, k.p[8] * 0.0025f * fs, n, k.freeze);
        eq.set(shelfDb(k.p[4]), shelfDb(k.p[5]), expMap(k.p[9], 1500.0f, 12000.0f), 350.0f, 0.707f, fs);
        earlyG = std::min(1.0f, 2.0f * (1.0f - k.p[6])); lateG = std::min(1.0f, 2.0f * k.p[6]);
        gateTo(k.freeze);
    }
    void process(float inL, float inR, float& wL, float& wR) override
    {
        const float g = gate() * 0.5f;
        float l = inL * g, r = inR * g;
        pre.run(l, r);
        er[0].push(l); er[1].push(r);
        static const float tl[11][2] = { {4.3f, .9f}, {7.9f, -.7f}, {11.3f, .6f}, {15.1f, -.55f}, {19.7f, .5f}, {23.9f, -.42f}, {29.3f, .38f}, {35.1f, -.3f}, {41.7f, .26f}, {49.3f, -.2f}, {57.1f, .16f} };
        static const float tr[11][2] = { {5.1f, .88f}, {8.7f, -.72f}, {12.9f, .58f}, {16.3f, -.5f}, {21.1f, .48f}, {26.3f, -.4f}, {31.7f, .34f}, {38.3f, -.28f}, {45.3f, .24f}, {52.7f, -.18f}, {59.9f, .14f} };
        float eL = 0.0f, eR = 0.0f;
        const float m = 0.001f * fs * scale;
        for (int i = 0; i < 11; ++i)
        {
            eL += tl[i][1] * er[0].tap(1 + (int)(tl[i][0] * m));
            eR += tr[i][1] * er[1].tap(1 + (int)(tr[i][0] * m));
        }
        for (auto& a : difL) l = a.run(l);
        for (auto& a : difR) r = a.run(r);
        float oL, oR;
        tk.process(l, r, oL, oR);
        wL = (earlyG * 0.9f * eL + lateG * 2.2f * oL) * trim;
        wR = (earlyG * 0.9f * eR + lateG * 2.2f * oR) * trim;
        eq.run(wL, wR);
    }
};

// ------------------------------------------------------------------------------------------------------------------
// 3. PLATE: Dattorro's plate tank ("Effect Design Part 1", figure 1, table 2). Size scales the tank delays, decay is
//    set from RT60, damping low/high in the loop, distance narrows the image, a pre-reverb tone tilt.
//    p: 1 decay, 2 size, 3 pre-delay, 4 low damp, 5 high damp, 6 distance, 7 diffusion, 8 modulation, 9 tone
// ------------------------------------------------------------------------------------------------------------------
struct Plate : Algo
{
    Plate() { trim = 2.25f; }
    Pre pre;
    Ap in1, in2, in3, in4, tankApL, tankApR, ap2L, ap2R;
    Line dlyL1, dlyR1, dlyL2, dlyR2;
    LP1 bw, dampL, dampR, hpL, hpR, toneLp;
    Osc lfoL, lfoR;
    float r = 1.0f, decay = 0.5f, exc = 16.0f, sc = 1.0f, width = 1.0f, toneT = 0.5f, rate = 1.0f;
    float fbL = 0.0f, fbR = 0.0f;
    static int sz(double n) { return (int)(n * 1.5 * kMaxFs / 29761.0) + 64; }
    void alloc() override
    {
        pre.alloc((int)(0.52 * kMaxFs));
        in1.alloc(sz(142)); in2.alloc(sz(107)); in3.alloc(sz(379)); in4.alloc(sz(277));
        tankApL.alloc(sz(672 + 40)); tankApR.alloc(sz(908 + 40));
        dlyL1.alloc(sz(4453)); dlyR1.alloc(sz(4217)); ap2L.alloc(sz(1800)); ap2R.alloc(sz(2656));
        dlyL2.alloc(sz(3720)); dlyR2.alloc(sz(3163));
        add(pre); add(in1); add(in2); add(in3); add(in4); add(tankApL); add(tankApR); add(ap2L); add(ap2R); add(dlyL1); add(dlyR1); add(dlyL2); add(dlyR2);
    }
    void prepare(float sampleRate) override
    {
        base(sampleRate); pre.prepare(fs);
        r = fs / 29761.0f;
        tankApL.set(672 * r, -0.7f); tankApR.set(908 * r, -0.7f);
        ap2L.set(1800 * r, 0.5f); ap2R.set(2656 * r, 0.5f);
        lfoL.setHz(1.0f, fs); lfoR.setHz(0.77f, fs); lfoR.phase(1.3f);
        bw.a = lpCoef(10500.0f, fs);
        toneLp.a = lpCoef(2500.0f, fs);
    }
    void clear() override
    {
        pre.clear(); in1.clear(); in2.clear(); in3.clear(); in4.clear(); tankApL.clear(); tankApR.clear();
        dlyL1.clear(); dlyR1.clear(); ap2L.clear(); ap2R.clear(); dlyL2.clear(); dlyR2.clear();
        bw.z = dampL.z = dampR.z = hpL.z = hpR.z = toneLp.z = 0.0f; fbL = fbR = 0.0f;
    }
    void control(const Knobs& k, int) override
    {
        pre.setMs(preMs(k.p[3]), fs); pre.ctl();
        sc = 0.6f + 0.85f * k.p[2];
        const float rt = rtOf(k.p[1]);
        // four decay passes per full loop of about 0.726 s * size
        const bool hold = rt <= 0.0f || k.freeze;      // infinite / frozen: nothing may leak out of the loop
        decay = hold ? 1.0f : clampf(std::pow(10.0f, -0.5445f * sc / rt), 0.0f, 0.99995f);
        const float dampHz = expMap(k.p[5], 1200.0f, 16000.0f);
        dampL.a = dampR.a = hold ? 1.0f : lpCoef(dampHz, fs);
        hpL.a = hpR.a = hold ? 0.0f : lpCoef(expMap(k.p[4], 15.0f, 500.0f), fs);
        const float g1 = 0.3f + 0.6f * k.p[7], g2 = 0.25f + 0.5f * k.p[7];
        in1.set(142 * r, g1); in2.set(107 * r, g1); in3.set(379 * r, g2); in4.set(277 * r, g2);
        exc = (2.0f + 30.0f * k.p[8]) * r;
        width = 1.0f - 0.75f * k.p[6];
        toneT = k.p[9];
        lfoL.renorm(); lfoR.renorm();
        gateTo(k.freeze);
    }
    float tp(const Line& l, int at) const { return l.tap(1 + (int)((float)at * r * sc)); }
    void process(float inL, float inR, float& wL, float& wR) override
    {
        float l = inL, rr = inR;
        pre.run(l, rr);
        float x = 0.5f * (l + rr) * gate();
        const float lo = toneLp.run(x);
        x = toneT < 0.5f ? lerpf(lo, x, toneT * 2.0f) : x + (x - lo) * (toneT - 0.5f) * 1.6f;
        x = in4.run(in3.run(in2.run(in1.run(bw.run(x)))));
        float a = x + decay * fbR;
        a = tankApL.runAt(a, 672 * r + exc * (1.0f + lfoL.step()));
        const float d1 = dlyL1.tapf(4453 * r * sc);
        dlyL1.push(a);
        float b = dampL.run(d1); b -= hpL.run(b); b *= decay;
        b = ap2L.run(b);
        const float d2 = dlyL2.tapf(3720 * r * sc);
        dlyL2.push(b);
        float c = x + decay * fbL;
        c = tankApR.runAt(c, 908 * r + exc * (1.0f + lfoR.step()));
        const float e1 = dlyR1.tapf(4217 * r * sc);
        dlyR1.push(c);
        float e = dampR.run(e1); e -= hpR.run(e); e *= decay;
        e = ap2R.run(e);
        const float e2 = dlyR2.tapf(3163 * r * sc);
        dlyR2.push(e);
        fbL = d2; fbR = e2;
        const float oL = 0.6f * (tp(dlyR1, 266) + tp(dlyR1, 2974) - tp(ap2R.ln, 1913) + tp(dlyR2, 1996)
                                 - tp(dlyL1, 1990) - tp(ap2L.ln, 187) - tp(dlyL2, 1066));
        const float oR = 0.6f * (tp(dlyL1, 353) + tp(dlyL1, 3627) - tp(ap2L.ln, 1228) + tp(dlyL2, 2673)
                                 - tp(dlyR1, 2111) - tp(ap2R.ln, 335) - tp(dlyR2, 121));
        const float m = 0.5f * (oL + oR);
        wL = (m + (oL - m) * width) * trim;
        wR = (m + (oR - m) * width) * trim;
    }
};

// ------------------------------------------------------------------------------------------------------------------
// 4. SPRING: a loop delay with 20 stretched first-order allpasses (dispersion: the chirp), loop filters and a soft clip.
//    Tension sets pitch and chirp, number of springs mixes in 1..3 per side, a tube-style tremolo before the reverb
//    (it also modulates the dry signal), resonance at the high-damp frequency.
//    p: 1 decay, 2 tension, 3 number of springs, 4 low damp, 5 high damp, 6 tremolo depth, 7 tremolo rate,
//       8 modulation, 9 resonance
// ------------------------------------------------------------------------------------------------------------------
struct SpringLine
{
    static constexpr int kStages = 20;
    float x1[kStages] = {}, x2[kStages] = {}, y1[kStages] = {}, y2[kStages] = {};
    float a = 0.6f;
    Line loop;
    float len = 1000.0f, fb = 0.6f, hz = 0.0f, hpA = 0.01f, dripDepth = 4.0f;
    LP1 inLp, loopLp;
    Osc drip;
    void alloc() { loop.alloc((int)(0.07 * kMaxFs) + 64); }
    void clear()
    {
        loop.clear();
        for (int k = 0; k < kStages; ++k) x1[k] = x2[k] = y1[k] = y2[k] = 0.0f;
        hz = 0.0f; inLp.z = loopLp.z = 0.0f;
    }
    float process(float x)
    {
        x = inLp.run(x);
        const float back = loop.tapf(len + dripDepth * (1.0f + drip.step()));
        float u = x + fb * back;
        for (int k = 0; k < kStages; ++k)
        {
            const float y = a * u + x2[k] - a * y2[k];
            x2[k] = x1[k]; x1[k] = u; y2[k] = y1[k]; y1[k] = y;
            u = y;
        }
        u = loopLp.run(u);
        hz += hpA * (u - hz);
        u = softClip(u - hz);
        loop.push(u);
        return u;
    }
};

struct Spring : Algo
{
    Spring() { trim = 1.23f; }
    SpringLine sl[2][3];
    Osc trem;
    Bq res[2];
    float gSp[3] = { 1.0f, 0.0f, 0.0f }, tg = 1.0f, depth = 0.0f;
    void alloc() override { for (auto& c : sl) for (auto& sp : c) { sp.alloc(); add(sp.loop); } }
    void prepare(float sampleRate) override { base(sampleRate); replacesDry = true; trem.setHz(4.0f, fs); }
    void clear() override { for (auto& c : sl) for (auto& s : c) s.clear(); res[0].clear(); res[1].clear(); }
    void control(const Knobs& k, int) override
    {
        static const float ms[2][3] = { { 36.7f, 29.3f, 43.1f }, { 41.3f, 33.7f, 47.9f } };
        static const float co[2][3] = { { 0.60f, 0.55f, 0.66f }, { 0.63f, 0.58f, 0.69f } };
        static const float dh[2][3] = { { 0.9f, 1.3f, 0.7f }, { 1.17f, 0.8f, 1.5f } };
        const float rt = rtOf(k.p[1]);
        const float tens = k.p[2];
        const float msScale = lerpf(1.45f, 0.7f, tens);
        const float nSp = 1.0f + k.p[3] * 2.0f;
        gSp[0] = 1.0f; gSp[1] = clampf(nSp - 1.0f, 0.0f, 1.0f); gSp[2] = clampf(nSp - 2.0f, 0.0f, 1.0f);
        const float hiHz = expMap(k.p[5], 1500.0f, 8000.0f);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 3; ++i)
            {
                SpringLine& s = sl[c][i];
                s.len = ms[c][i] * msScale * 0.001f * fs;
                s.a = clampf(co[c][i] * lerpf(0.75f, 1.2f, tens), 0.1f, 0.88f);
                const float loopT = s.len / fs;
                s.fb = (rt <= 0.0f || k.freeze) ? 0.9996f : std::min(0.97f, std::pow(10.0f, -3.0f * loopT / rt));
                s.inLp.a = lpCoef(hiHz * 1.3f, fs);
                const bool hold = rt <= 0.0f || k.freeze;          // a held spring must not lose its middle to the loop filters
                s.loopLp.a = lpCoef(hold ? 14000.0f : hiHz, fs);
                s.hpA = lpCoef(hold ? 15.0f : expMap(k.p[4], 30.0f, 400.0f), fs);
                s.drip.setHz(dh[c][i], fs);
                s.dripDepth = 0.00012f * fs * (1.0f + 6.0f * k.p[8]);
                s.drip.renorm();
            }
        for (int c = 0; c < 2; ++c) res[c].peak(hiHz, 14.0f * k.p[9], 2.5f, fs);
        trem.setHz(expMap(k.p[7], 0.5f, 12.0f), fs); trem.renorm();
        depth = k.p[6];
        gateTo(k.freeze);
    }
    void process(float inL, float inR, float& wL, float& wR) override
    {
        const float g = 1.0f - depth * 0.5f * (1.0f + trem.step());
        dryL = inL * g; dryR = inR * g;
        const float gt = gate();
        const float xin[2] = { dryL * gt, dryR * gt };
        float o[2];
        const float norm = 1.0f / (1.0f + 0.5f * (gSp[1] + gSp[2]));
        for (int c = 0; c < 2; ++c)
        {
            float acc = sl[c][0].process(xin[c]);
            if (gSp[1] > 0.001f) acc += gSp[1] * sl[c][1].process(xin[c]);
            if (gSp[2] > 0.001f) acc += gSp[2] * sl[c][2].process(xin[c]);
            o[c] = res[c].run(acc * norm * 1.6f);
        }
        wL = o[0] * trim; wR = o[1] * trim;
    }
};

// ------------------------------------------------------------------------------------------------------------------
// 5. DUALVERB: two reverbs (A: hall-like, B: dense and short-lined), each with decay, pre-delay and tone, then blended.
//    p: 1 A decay, 2 size, 3 A pre-delay, 4 A tone, 5 B tone, 6 B decay, 7 B pre-delay, 8 A/B mix, 9 resonance
// ------------------------------------------------------------------------------------------------------------------
struct Dual : Algo
{
    Dual() { trim = 0.86f; }
    struct V
    {
        Pre pre; Ap difL[3], difR[3]; Tank tk; Svf tone[2]; float t = 0.5f;
    } a, b;
    float mixA = 0.7f, mixB = 0.7f;
    void alloc() override
    {
        for (V* v : { &a, &b })
        {
            v->pre.alloc((int)(0.52 * kMaxFs));
            for (auto& x : v->difL) x.alloc((int)(0.012 * kMaxFs));
            for (auto& x : v->difR) x.alloc((int)(0.012 * kMaxFs));
        }
        a.tk.alloc((int)(0.0833 * 1.7 * kMaxFs) + 64); b.tk.alloc((int)(0.0497 * 1.7 * kMaxFs) + 64);
        for (V* v : { &a, &b }) { add(v->pre); for (auto& x : v->difL) add(x); for (auto& x : v->difR) add(x); add(v->tk); }
    }
    void prepare(float sampleRate) override
    {
        base(sampleRate); a.pre.prepare(fs); b.pre.prepare(fs);
        a.tk.setup(tbl::dualA, tbl::modHalf, tbl::rates, fs); b.tk.setup(tbl::dualB, tbl::modAll, tbl::rates, fs);
        static const float dl[3] = { 3.7f, 5.9f, 9.1f }, dr[3] = { 4.1f, 6.3f, 8.7f };
        for (int i = 0; i < 3; ++i)
        {
            a.difL[i].set(dl[i] * 0.001f * fs, 0.62f); a.difR[i].set(dr[i] * 0.001f * fs, 0.62f);
            b.difL[i].set(dl[i] * 0.7f * 0.001f * fs, 0.7f); b.difR[i].set(dr[i] * 0.7f * 0.001f * fs, 0.7f);
        }
    }
    void clear() override
    {
        for (V* v : { &a, &b })
        {
            v->pre.clear(); for (auto& x : v->difL) x.clear(); for (auto& x : v->difR) x.clear(); v->tk.clear();
            v->tone[0].clear(); v->tone[1].clear();
        }
    }
    void control(const Knobs& k, int n) override
    {
        a.pre.setMs(preMs(k.p[3]), fs); a.pre.ctl(); b.pre.setMs(preMs(k.p[7]), fs); b.pre.ctl();
        a.tk.control(0.5f + 1.1f * k.p[2], rtOf(k.p[1]), 1.0f, 0.6f, 300.0f, 1500.0f, 0.0006f * fs, n, k.freeze);
        b.tk.control(0.4f + 0.9f * k.p[2], rtOf(k.p[6]), 1.0f, 0.5f, 300.0f, 1500.0f, 0.0004f * fs, n, k.freeze);
        const float q = 0.7f + 3.0f * k.p[9];
        a.t = k.p[4]; b.t = k.p[5];
        for (int c = 0; c < 2; ++c)
        {
            if (a.t < 0.49f) a.tone[c].set(expMap(a.t * 2.0f, 500.0f, 18000.0f), q, fs);
            else if (a.t > 0.51f) a.tone[c].set(expMap((a.t - 0.5f) * 2.0f, 20.0f, 900.0f), q, fs);
            if (b.t < 0.49f) b.tone[c].set(expMap(b.t * 2.0f, 500.0f, 18000.0f), q, fs);
            else if (b.t > 0.51f) b.tone[c].set(expMap((b.t - 0.5f) * 2.0f, 20.0f, 900.0f), q, fs);
        }
        mixA = std::cos(k.p[8] * 0.5f * kPi) * 1.2f; mixB = std::sin(k.p[8] * 0.5f * kPi) * 1.2f;
        gateTo(k.freeze);
    }
    static float toneRun(Svf& s, float t, float x)
    {
        if (t < 0.49f) return s.lp(x);
        if (t > 0.51f) return s.hp(x);
        return x;
    }
    void process(float inL, float inR, float& wL, float& wR) override
    {
        const float g = gate() * 0.5f;
        float l = inL * g, r = inR * g;
        float al = l, ar = r, bl = l, br = r;
        a.pre.run(al, ar); b.pre.run(bl, br);
        for (auto& x : a.difL) al = x.run(al);
        for (auto& x : a.difR) ar = x.run(ar);
        for (auto& x : b.difL) bl = x.run(bl);
        for (auto& x : b.difR) br = x.run(br);
        float aoL, aoR, boL, boR;
        a.tk.process(al, ar, aoL, aoR); b.tk.process(bl, br, boL, boR);
        aoL = toneRun(a.tone[0], a.t, aoL * 1.8f); aoR = toneRun(a.tone[1], a.t, aoR * 1.8f);
        boL = toneRun(b.tone[0], b.t, boL * 1.8f); boR = toneRun(b.tone[1], b.t, boR * 1.8f);
        wL = (mixA * aoL + mixB * boL) * trim; wR = (mixA * aoR + mixB * boR) * trim;
    }
};

// ------------------------------------------------------------------------------------------------------------------
// 6. REVERSE REVERB: the input goes through a reverb whose tail fills a window of DECAY length, the window is played
//    backwards (a swell that ends where the sound started), followed by a forward reverb (SIZE). Feedback re-records
//    the output (delay = the window), LATE adds the dry sound at the moment the swell lands. Diffusion 0 skips the
//    first reverb: a mechanical reverse stutter.
//    p: 1 window, 2 size (forward reverb), 3 feedback, 4 low shelf, 5 high shelf, 6 late dry, 7 diffusion,
//       8 detune modulation, 9 contour
// ------------------------------------------------------------------------------------------------------------------
struct Reverse : Algo
{
    Reverse() { trim = 1.10f; }
    Tank src, fwd;
    Ap dif[2][2];
    std::vector<float> buf[2][2];     // [which][channel]
    bool bufDirty = false;
    size_t bufAt = 0;
    Line dryDl[2], vib[2];
    Osc lfo;
    ShelfPair eq;
    int cap = 0, N = 9600, Nplay = 0, w = 0, pi = 0, rec = 0, wantN = 9600;
    float fb = 0.0f, late = 0.0f, size = 0.0f, diff = 0.5f, vibDepth = 0.0f, lastL = 0.0f, lastR = 0.0f;
    void alloc() override
    {
        cap = (int)(3.05 * kMaxFs);
        for (auto& a : buf) for (auto& c : a) c.assign((size_t)cap + 2, 0.0f);
        dryDl[0].alloc(cap + 8); dryDl[1].alloc(cap + 8);
        vib[0].alloc((int)(0.03 * kMaxFs)); vib[1].alloc((int)(0.03 * kMaxFs));
        src.alloc((int)(0.0805 * 1.6 * kMaxFs) + 64); fwd.alloc((int)(0.0805 * 1.6 * kMaxFs) + 64);
        for (auto& c : dif) for (auto& a : c) a.alloc((int)(0.02 * kMaxFs));
        add(dryDl[0]); add(dryDl[1]); add(vib[0]); add(vib[1]); add(src); add(fwd); for (auto& c : dif) for (auto& a : c) add(a);
    }
    void prepare(float sampleRate) override
    {
        base(sampleRate);
        src.setup(tbl::hall, tbl::modHalf, tbl::rates, fs); fwd.setup(tbl::hall, tbl::modHalf, tbl::rates, fs);
        static const float dd[2][2] = { { 5.3f, 11.7f }, { 5.9f, 10.9f } };
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 2; ++i) dif[c][i].set(dd[c][i] * 0.001f * fs, 0.5f);
        lfo.setHz(0.9f, fs);
        N = wantN = (int)(0.4f * fs); Nplay = 0; w = pi = 0;
    }
    bool cleanSome() override
    {
        if (!Algo::cleanSome()) return false;
        if (!bufDirty) return true;
        const size_t n = buf[0][0].size();
        for (int k = 0; k < 2; ++k)
        {
            const size_t e = std::min(bufAt + 4096, n);
            for (auto& a : buf) for (auto& c : a) std::fill(c.begin() + (std::ptrdiff_t)bufAt, c.begin() + (std::ptrdiff_t)e, 0.0f);
            bufAt = e;
            if (bufAt >= n) { bufAt = 0; bufDirty = false; return true; }
        }
        return false;
    }
    void clear() override
    {
        if (bufDirty) { for (auto& a : buf) for (auto& c : a) std::fill(c.begin(), c.end(), 0.0f); bufDirty = false; bufAt = 0; }
        dryDl[0].clear(); dryDl[1].clear(); vib[0].clear(); vib[1].clear();
        src.clear(); fwd.clear(); for (auto& c : dif) for (auto& a : c) a.clear(); eq.clear();
        Nplay = 0; w = pi = 0; rec = 0; lastL = lastR = 0.0f;
    }
    void control(const Knobs& k, int n) override
    {
        wantN = (int)clampf(0.08f * std::pow(37.5f, k.p[1]) * fs, 512.0f, (float)cap - 8.0f);
        if (Nplay == 0 && w < 16) N = wantN;          // nothing recorded yet: the first window already follows the knob
        const float rt = std::max(0.2f, (float)wantN / fs * 0.9f);
        src.control(1.0f, rt, 1.0f, 0.7f, 300.0f, 1500.0f, 0.0012f * fs, n, false);
        const float srcPeak = src.peakGain(1.0f, rt);
        fwd.control(0.8f + 0.6f * k.p[2], 0.4f + 2.5f * k.p[2], 1.0f, 0.6f, 300.0f, 1500.0f, 0.001f * fs, n, false);
        size = k.p[2]; fb = std::min(0.6f, k.p[3] * 0.8f / ((1.5f + 2.0f * k.p[2]) * srcPeak)); late = k.p[6];
        diff = k.p[7];
        for (auto& c : dif) for (auto& a : c) a.g = 0.2f + 0.5f * diff;
        vibDepth = k.p[8] * 0.0009f * fs;
        const float span = 1.0f + 3.0f * k.p[9];
        eq.set(shelfDb(k.p[4]), shelfDb(k.p[5]), 3000.0f * span, 350.0f / span, 0.707f, fs);
        lfo.renorm();
        gateTo(false);
    }
    void process(float inL, float inR, float& wL, float& wR) override
    {
        float l = inL, r = inR;
        if (vibDepth > 0.0f)
        {
            vib[0].push(l); vib[1].push(r);
            const float d = vibDepth * (1.0f + lfo.step()) + 2.0f;
            l = vib[0].tapf(d); r = vib[1].tapf(d);
        }
        float sl = l + fb * lastL, sr = r + fb * lastR;
        if (diff > 0.02f)
        {
            float oL, oR;
            src.process(sl * 0.5f, sr * 0.5f, oL, oR);
            sl = 1.8f * oL; sr = 1.8f * oR;
        }
        buf[rec][0][(size_t)w] = sl; buf[rec][1][(size_t)w] = sr; bufDirty = true;
        float pL = 0.0f, pR = 0.0f;
        if (Nplay > 8)
        {
            const int j = Nplay - 1 - pi;
            const float u = (float)pi / (float)Nplay;
            const float env = u < 0.01f ? u / 0.01f : (u > 0.92f ? (1.0f - u) / 0.08f : 1.0f);
            pL = buf[rec ^ 1][0][(size_t)j] * env; pR = buf[rec ^ 1][1][(size_t)j] * env;
            if (++pi >= Nplay) pi = Nplay;
        }
        if (++w >= N)
        {
            rec ^= 1; Nplay = N; N = wantN; w = 0; pi = 0;
        }
        for (int i = 0; i < 2; ++i) { pL = dif[0][i].run(pL); pR = dif[1][i].run(pR); }
        float fl, fr;
        fwd.process(pL * 0.5f, pR * 0.5f, fl, fr);
        dryDl[0].push(inL); dryDl[1].push(inR);
        float oL = pL + size * 1.8f * fl, oR = pR + size * 1.8f * fr;
        if (late > 0.0f && Nplay > 8) { oL += late * dryDl[0].tap(Nplay); oR += late * dryDl[1].tap(Nplay); }
        eq.run(oL, oR);
        lastL = softClip(oL); lastR = softClip(oR);
        wL = oL * trim; wR = oR * trim;
    }
};

// ------------------------------------------------------------------------------------------------------------------
// 7. MODECHOVERB: reverb (infinite at the top of DECAY) into a feedback echo, with swept-reverb / flange / chorus
//    modulation. After the H8000 structure the manual describes.
//    p: 1 decay, 2 size, 3 echo time, 4 low shelf, 5 high shelf, 6 echo feedback, 7 mod rate, 8 modulation type+depth,
//       9 echo tone
// ------------------------------------------------------------------------------------------------------------------
struct ModEcho : Algo
{
    ModEcho() { trim = 0.79f; }
    Tank tk;
    Ap dif[2][2];
    Line ed[2], mf[2];
    LP1 etone[2];
    Osc lfo;
    ShelfPair eq;
    float echoD = 4800.0f, efb = 0.4f, tD = 4800.0f, type = 0.0f, depth = 0.0f;   // type: 0 sweep, 1 flange, 2 chorus
    float eCoef = 0.0f;
    void alloc() override
    {
        tk.alloc((int)(0.1037 * 2.4 * kMaxFs) + 64);
        for (auto& c : dif) for (auto& a : c) a.alloc((int)(0.02 * kMaxFs));
        ed[0].alloc((int)(1.1 * kMaxFs)); ed[1].alloc((int)(1.1 * kMaxFs));
        mf[0].alloc((int)(0.04 * kMaxFs)); mf[1].alloc((int)(0.04 * kMaxFs));
        add(tk); for (auto& c : dif) for (auto& a : c) add(a); add(ed[0]); add(ed[1]); add(mf[0]); add(mf[1]);
    }
    void prepare(float sampleRate) override
    {
        base(sampleRate);
        tk.setup(tbl::echoVerb, tbl::modAll, tbl::rates, fs);
        static const float dd[2][2] = { { 4.1f, 9.7f }, { 4.7f, 8.9f } };
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 2; ++i) dif[c][i].set(dd[c][i] * 0.001f * fs, 0.65f);
        lfo.setHz(0.5f, fs);
    }
    void clear() override
    {
        tk.clear(); for (auto& c : dif) for (auto& a : c) a.clear();
        ed[0].clear(); ed[1].clear(); mf[0].clear(); mf[1].clear(); etone[0].z = etone[1].z = 0.0f; eq.clear();
    }
    void control(const Knobs& k, int n) override
    {
        const float fx = k.p[8];
        type = fx < 0.34f ? 0.0f : (fx < 0.67f ? 1.0f : 2.0f);
        depth = fx < 0.34f ? fx / 0.34f : (fx < 0.67f ? (fx - 0.34f) / 0.33f : (fx - 0.67f) / 0.33f);
        const float rate = expMap(k.p[7], 0.05f, 10.0f);
        tk.setRate(rate / 0.5f);
        tk.control(0.35f + 1.9f * k.p[2], rtOf(k.p[1]), 1.0f, 0.65f, 350.0f, 2000.0f,
                   type == 0.0f ? depth * 0.010f * fs : 0.0004f * fs, n, k.freeze);
        lfo.setHz(rate, fs); lfo.renorm();
        echoD = clampf(lerpf(0.02f, 1.0f, std::pow(k.p[3], 1.4f)) * fs, 8.0f, (float)ed[0].size() - 8.0f);
        efb = k.p[6] >= 0.99f ? 1.0f : k.p[6] * 0.93f;
        eCoef = lpCoef(expMap(k.p[9], 800.0f, 12000.0f), fs);
        eq.set(shelfDb(k.p[4]), shelfDb(k.p[5]), 2000.0f, 350.0f, 0.707f, fs);
        gateTo(k.freeze);
    }
    void process(float inL, float inR, float& wL, float& wR) override
    {
        const float g = gate() * 0.5f;
        float l = inL * g, r = inR * g;
        for (int i = 0; i < 2; ++i) { l = dif[0][i].run(l); r = dif[1][i].run(r); }
        float oL, oR;
        tk.process(l, r, oL, oR);
        oL *= 1.8f; oR *= 1.8f;
        const float s = lfo.step(), c = lfo.c;
        if (type == 1.0f && depth > 0.0f)            // flanger: short swept delay with feedback
        {
            const float dL = (0.0008f + 0.0030f * (0.5f + 0.5f * s)) * fs, dR = (0.0008f + 0.0030f * (0.5f + 0.5f * c)) * fs;
            const float yL = mf[0].tapf(dL), yR = mf[1].tapf(dR);
            mf[0].push(oL + 0.6f * yL); mf[1].push(oR + 0.6f * yR);
            oL = oL + depth * (yL - oL * 0.3f); oR = oR + depth * (yR - oR * 0.3f);
        }
        else if (type == 2.0f && depth > 0.0f)       // chorus
        {
            const float dL = (0.012f + 0.005f * s) * fs, dR = (0.012f + 0.005f * c) * fs;
            mf[0].push(oL); mf[1].push(oR);
            oL = oL + depth * mf[0].tapf(dL); oR = oR + depth * mf[1].tapf(dR);
        }
        const float yL = ed[0].tapf(echoD), yR = ed[1].tapf(echoD);
        ed[0].push(softClip(oL + efb * etone[0].run(yL))); ed[1].push(softClip(oR + efb * etone[1].run(yR)));
        float eL = oL + yL, eR = oR + yR;
        eq.run(eL, eR);
        wL = eL * trim; wR = eR * trim;
    }
};

// ------------------------------------------------------------------------------------------------------------------
// 8. BLACKHOLE: a very large FDN. GRAVITY below its middle is the inverse decay (the input goes through a growing
//    tap build-up so the sound swells, then is cut), above is regular decay up to infinite. Feedback around everything.
//    p: 1 gravity, 2 size, 3 pre-delay, 4 low shelf, 5 high shelf, 6 mod depth, 7 mod rate, 8 feedback, 9 resonance
// ------------------------------------------------------------------------------------------------------------------
struct Blackhole : Algo
{
    Blackhole() { trim = 1.50f; }
    Pre pre;
    Tank tk;
    Ap dif[2][3];
    Line inv[2];
    ShelfPair eq;
    LP1 dc[2];
    float fbG = 0.0f, invT = 0.0f, lastL = 0.0f, lastR = 0.0f;
    bool inverse = false;
    void alloc() override
    {
        pre.alloc((int)(0.52 * kMaxFs));
        tk.alloc((int)(0.1517 * 3.0 * kMaxFs) + (int)(0.02 * kMaxFs) + 64);
        for (auto& c : dif) for (auto& a : c) a.alloc((int)(0.03 * kMaxFs));
        inv[0].alloc((int)(2.2 * kMaxFs)); inv[1].alloc((int)(2.2 * kMaxFs));
        add(pre); add(tk); for (auto& c : dif) for (auto& a : c) add(a); add(inv[0]); add(inv[1]);
    }
    void prepare(float sampleRate) override
    {
        base(sampleRate); pre.prepare(fs);
        tk.setup(tbl::big, tbl::modAll, tbl::rates, fs);
        static const float dd[2][3] = { { 6.1f, 11.3f, 19.7f }, { 6.7f, 10.9f, 21.1f } };
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 3; ++i) dif[c][i].set(dd[c][i] * 0.001f * fs, 0.66f);
        for (auto& d : dc) d.a = lpCoef(25.0f, fs);
    }
    void clear() override
    {
        pre.clear(); tk.clear(); for (auto& c : dif) for (auto& a : c) a.clear();
        inv[0].clear(); inv[1].clear(); eq.clear(); dc[0].z = dc[1].z = 0.0f; lastL = lastR = 0.0f;
    }
    void control(const Knobs& k, int n) override
    {
        pre.setMs(preMs(k.p[3]), fs); pre.ctl();
        const float gv = k.p[1];
        inverse = gv < 0.5f;
        float rt;
        if (inverse) { rt = 0.4f + 1.2f * (0.5f - gv) * 2.0f; invT = lerpf(1.8f, 0.25f, std::pow((0.5f - gv) * 2.0f, 0.7f)); }
        else { rt = gv >= 0.99f ? 0.0f : 2.0f * std::pow(15.0f, (gv - 0.5f) / 0.49f); invT = 0.0f; }
        tk.setRate(0.4f + 8.0f * k.p[7]);
        const float size = 0.3f + 2.7f * k.p[2];
        tk.control(size, rt, 1.0f, 0.55f, 350.0f, 2000.0f, k.p[6] * 0.006f * fs, n, k.freeze);
        eq.set(shelfDb(k.p[4]), shelfDb(k.p[5]), 2000.0f, 350.0f, 0.55f + 2.2f * k.p[9], fs);
        // feedback: 100 % brings the loop gain at the tank's strongest resonance to 0.9, never above (a lossless tank takes none)
        fbG = (rt <= 0.0f || k.freeze) ? 0.0f : std::min(0.72f, k.p[8] * 0.8f / (0.67f * tk.peakGain(size, rt)));
        gateTo(k.freeze);
    }
    void process(float inL, float inR, float& wL, float& wR) override
    {
        const float g = gate() * 0.5f;
        float l = inL * g, r = inR * g;
        pre.run(l, r);
        if (inverse)
        {
            inv[0].push(l); inv[1].push(r);
            float al = 0.0f, ar = 0.0f;
            const float step = invT * fs / 16.0f;
            for (int i = 1; i <= 16; ++i)
            {
                const float gi = (float)(i * i) * (1.0f / 256.0f);          // the later the echo, the louder: a swell
                al += gi * inv[0].tap(1 + (int)(step * (float)i));
                ar += gi * inv[1].tap(1 + (int)(step * (float)i));
            }
            l = al * 0.8f; r = ar * 0.8f;
        }
        l += fbG * lastL; r += fbG * lastR;          // the feedback goes straight into the tank: the build-up stays out of the loop
        for (int i = 0; i < 3; ++i) { l = dif[0][i].run(l); r = dif[1][i].run(r); }
        float oL, oR;
        tk.process(l, r, oL, oR);
        oL *= 1.6f; oR *= 1.6f;
        lastL = softClip(oL - dc[0].run(oL)); lastR = softClip(oR - dc[1].run(oR));
        eq.run(oL, oR);
        wL = oL * trim; wR = oR * trim;
    }
};

// ------------------------------------------------------------------------------------------------------------------
// 9. MANGLEDVERB: a non-standard stereo FDN into distortion, with 3-band EQ before it and a wobble detune after it.
//    p: 1 decay, 2 size, 3 pre-delay, 4 low, 5 high, 6 overdrive type/amount, 7 output, 8 wobble, 9 mid
// ------------------------------------------------------------------------------------------------------------------
struct Mangled : Algo
{
    Mangled() { trim = 3.10f; }
    Pre pre;
    Tank tk;
    Ap dif[2][2];
    Bands3 band;
    Line wob[2];
    Osc lfo;
    LP1 dc[2];
    float drive = 1.0f, outG = 1.0f, wobDepth = 0.0f;
    int type = 0;
    void alloc() override
    {
        pre.alloc((int)(0.52 * kMaxFs));
        tk.alloc((int)(0.0671 * 2.2 * kMaxFs) + 64);
        for (auto& c : dif) for (auto& a : c) a.alloc((int)(0.02 * kMaxFs));
        wob[0].alloc((int)(0.03 * kMaxFs)); wob[1].alloc((int)(0.03 * kMaxFs));
        add(pre); add(tk); for (auto& c : dif) for (auto& a : c) add(a); add(wob[0]); add(wob[1]);
    }
    void prepare(float sampleRate) override
    {
        base(sampleRate); pre.prepare(fs);
        tk.setup(tbl::mangled, tbl::modAll, tbl::rates, fs);
        static const float dd[2][2] = { { 3.3f, 8.1f }, { 3.9f, 7.3f } };
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 2; ++i) dif[c][i].set(dd[c][i] * 0.001f * fs, 0.6f);
        band.setup(300.0f, 1500.0f, fs);
        for (auto& d : dc) d.a = lpCoef(20.0f, fs);
        lfo.setHz(1.0f, fs);
    }
    void clear() override
    {
        pre.clear(); tk.clear(); for (auto& c : dif) for (auto& a : c) a.clear(); band.clear();
        wob[0].clear(); wob[1].clear(); dc[0].z = dc[1].z = 0.0f;
    }
    void control(const Knobs& k, int n) override
    {
        pre.setMs(preMs(k.p[3]), fs); pre.ctl();
        tk.control(0.25f + 1.6f * k.p[2], std::max(0.1f, 0.1f * std::pow(80.0f, k.p[1])), 1.0f, 0.6f, 300.0f, 1500.0f, 0.0008f * fs, n, k.freeze);
        band.gl = dbToGain(shelfDb(k.p[4]) * 0.8f); band.gh = dbToGain(shelfDb(k.p[5]) * 0.8f); band.gm = dbToGain(shelfDb(k.p[9]) * 0.8f);
        type = k.p[6] < 0.5f ? 0 : 1;
        const float amt = type == 0 ? k.p[6] * 2.0f : (k.p[6] - 0.5f) * 2.0f;
        drive = 1.0f + 24.0f * amt * amt;
        outG = dbToGain((k.p[7] - 0.5f) * 24.0f - 4.0f);
        lfo.setHz(0.3f + 5.0f * k.p[8], fs); lfo.renorm();
        wobDepth = k.p[8] * 0.004f * fs;
        gateTo(k.freeze);
    }
    float dist(float x) const
    {
        const float y = drive * x;
        if (type == 0) return softClip(y * 0.66f) / (0.35f + 0.65f * std::min(1.0f, 1.0f / drive + 0.3f));
        return clampf(y + 0.25f * y * y * (drive > 1.5f ? 1.0f : 0.0f), -1.1f, 1.0f) * 0.7f;
    }
    void process(float inL, float inR, float& wL, float& wR) override
    {
        const float g = gate() * 0.5f;
        float l = inL * g, r = inR * g;
        pre.run(l, r);
        for (int i = 0; i < 2; ++i) { l = dif[0][i].run(l); r = dif[1][i].run(r); }
        float oL, oR;
        tk.process(l, r, oL, oR);
        oL = band.run(0, oL * 1.8f); oR = band.run(1, oR * 1.8f);
        oL = dist(oL); oR = dist(oR);
        oL -= dc[0].run(oL); oR -= dc[1].run(oR);
        if (wobDepth > 0.0f)
        {
            wob[0].push(oL); wob[1].push(oR);
            const float s = lfo.step();
            oL = wob[0].tapf(wobDepth * (1.0f + s) + 2.0f); oR = wob[1].tapf(wobDepth * (1.0f + lfo.c) + 2.0f);
        }
        wL = oL * outG * trim; wR = oR * outG * trim;
    }
};

// ------------------------------------------------------------------------------------------------------------------
// 10. TREMOLOVERB: a big reverb behind a tremolo. Shapes: sine, triangle, peak, random, ramp, square, sample & hold,
//     envelope (follows the input), ADSR (triggered by the input), manual (the speed knob is the position).
//     p: 1 decay, 2 size, 3 pre-delay, 4 low shelf, 5 high shelf, 6 shape, 7 speed, 8 depth (mono below the middle,
//        stereo above), 9 high corner
// ------------------------------------------------------------------------------------------------------------------
struct Tremolo : Algo
{
    Tremolo() { trim = 1.13f; }
    Pre pre;
    Ap dif[2][3];
    Tank tk;
    ShelfPair eq;
    Rng rng{ 0x7A11u };
    float ph = 0.0f, inc = 0.0f, shapeX = 0.0f, speedX = 0.5f, dMono = 0.0f, dStereo = 0.0f;
    float rndA = 0.0f, rndB = 0.0f, shL = 0.0f, shR = 0.0f, envIn = 0.0f, envA = 0.01f, envR = 0.001f;
    float adsr = 0.0f, adsrRel = 0.999f;
    bool armed = true;
    int shape = 0;
    void alloc() override
    {
        pre.alloc((int)(0.52 * kMaxFs));
        for (auto& c : dif) for (auto& a : c) a.alloc((int)(0.02 * kMaxFs));
        tk.alloc((int)(0.0805 * 1.8 * kMaxFs) + 64);
        add(pre); for (auto& c : dif) for (auto& a : c) add(a); add(tk);
    }
    void prepare(float sampleRate) override
    {
        base(sampleRate); pre.prepare(fs);
        tk.setup(tbl::hall, tbl::modHalf, tbl::rates, fs);
        static const float dd[2][3] = { { 4.3f, 7.9f, 13.1f }, { 4.7f, 7.3f, 12.3f } };
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 3; ++i) dif[c][i].set(dd[c][i] * 0.001f * fs, 0.65f);
        envA = lpCoef(300.0f, fs); envR = lpCoef(8.0f, fs);
    }
    void clear() override
    {
        pre.clear(); tk.clear(); for (auto& c : dif) for (auto& a : c) a.clear(); eq.clear();
        ph = 0.0f; envIn = 0.0f; adsr = 0.0f; armed = true;
    }
    void control(const Knobs& k, int n) override
    {
        pre.setMs(preMs(k.p[3]), fs); pre.ctl();
        tk.control(0.5f + 1.2f * k.p[2], rtOf(k.p[1]), 1.0f, 0.7f, 300.0f, 1500.0f, 0.0004f * fs, n, k.freeze);
        eq.set(shelfDb(k.p[4]), shelfDb(k.p[5]), expMap(k.p[9], 1500.0f, 12000.0f), 350.0f, 0.707f, fs);
        shape = (int)std::min(9.0f, std::floor(k.p[6] * 10.0f));
        speedX = k.p[7];
        inc = expMap(k.p[7], 0.2f, 20.0f) / fs;
        const float d = k.p[8];
        dMono = d < 0.5f ? d * 2.0f : 0.0f; dStereo = d >= 0.5f ? (d - 0.5f) * 2.0f : 0.0f;
        adsrRel = std::exp(-1.0f / (expMap(k.p[7], 0.05f, 2.0f) * fs));
        gateTo(k.freeze);
    }
    float wave(float p)
    {
        switch (shape)
        {
            case 0: return 0.5f - 0.5f * std::cos(2.0f * kPi * p);                         // sine
            case 1: return p < 0.5f ? 2.0f * p : 2.0f - 2.0f * p;                           // triangle
            case 2: { const float t = p < 0.5f ? 2.0f * p : 2.0f - 2.0f * p; return t * t * t; }   // peak
            case 3: return rndA + (rndB - rndA) * (0.5f - 0.5f * std::cos(kPi * p));       // random (smooth)
            case 4: return 1.0f - p;                                                        // ramp down
            case 5: return p < 0.5f ? 1.0f : 0.0f;                                          // square
            case 6: return shL;                                                             // sample & hold
            default: return 1.0f;
        }
    }
    void process(float inL, float inR, float& wL, float& wR) override
    {
        const float g = gate() * 0.5f;
        float l = inL * g, r = inR * g;
        pre.run(l, r);
        for (int i = 0; i < 3; ++i) { l = dif[0][i].run(l); r = dif[1][i].run(r); }
        float oL, oR;
        tk.process(l, r, oL, oR);
        oL *= 1.8f; oR *= 1.8f;
        // detector (for the envelope and ADSR shapes)
        const float ax = std::fabs(inL) + std::fabs(inR);
        envIn += (ax > envIn ? envA : envR) * (ax - envIn);
        float gl = 1.0f, gr = 1.0f;
        if (shape == 7) { gl = gr = clampf(envIn * (1.0f + 12.0f * speedX), 0.0f, 1.0f); }
        else if (shape == 8)
        {
            if (armed && envIn > 0.04f) { adsr = 1.0f; armed = false; }
            if (!armed && envIn < 0.02f) armed = true;
            adsr *= adsrRel; gl = gr = adsr;
        }
        else if (shape == 9) { gl = gr = speedX; }
        else
        {
            ph += inc;
            if (ph >= 1.0f)
            {
                ph -= 1.0f; rndA = rndB; rndB = rng.uni(); shL = rng.uni(); shR = rng.uni();
            }
            float p2 = ph + 0.25f; p2 -= std::floor(p2);
            gl = wave(ph);
            gr = dStereo > 0.0f ? wave(p2) : gl;
            if (shape == 6 && dStereo > 0.0f) gr = shR;
        }
        const float dl = dMono + dStereo, dr = dMono + dStereo;
        oL *= 1.0f - dl * (1.0f - gl); oR *= 1.0f - dr * (1.0f - gr);
        eq.run(oL, oR);
        wL = oL * trim; wR = oR * trim;
    }
};

// ------------------------------------------------------------------------------------------------------------------
// 11. DYNAVERB: a reverb whose output is shaped by an Omnipressor-style dynamics section. The ratio knob runs from
//     gate, through expansion, compression and limiting to "dynamic reversal" (loud is squashed below quiet). The
//     sidechain knob mixes the detector between the input and the reverb output. DECAY at 0 uses it on the dry sound.
//     p: 1 decay, 2 size, 3 attack, 4 low shelf, 5 high shelf, 6 ratio, 7 release, 8 threshold, 9 sidechain
// ------------------------------------------------------------------------------------------------------------------
struct Dyna : Algo
{
    Dyna() { trim = 1.78f; }
    Ap dif[2][3];
    Tank tk;
    ShelfPair eq;
    float s = 0.0f, e = 0.0f, thrDb = -30.0f, sc = 0.0f, attA = 0.01f, relA = 0.001f, det = 0.0f, gdb = 0.0f, gAtt = 0.01f, gRel = 0.001f;
    bool standalone = false;
    void alloc() override
    {
        for (auto& c : dif) for (auto& a : c) a.alloc((int)(0.02 * kMaxFs));
        tk.alloc((int)(0.0805 * 1.7 * kMaxFs) + 64);
        for (auto& c : dif) for (auto& a : c) add(a); add(tk);
    }
    void prepare(float sampleRate) override
    {
        base(sampleRate);
        tk.setup(tbl::hall, tbl::modHalf, tbl::rates, fs);
        static const float dd[2][3] = { { 4.3f, 7.9f, 13.1f }, { 4.7f, 7.3f, 12.3f } };
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 3; ++i) dif[c][i].set(dd[c][i] * 0.001f * fs, 0.65f);
    }
    void clear() override { tk.clear(); for (auto& c : dif) for (auto& a : c) a.clear(); eq.clear(); det = 0.0f; gdb = 0.0f; }
    void control(const Knobs& k, int n) override
    {
        standalone = k.p[1] < 0.01f;
        tk.control(0.5f + 1.1f * k.p[2], rtOf(k.p[1]), 1.0f, 0.7f, 300.0f, 1500.0f, 0.0004f * fs, n, k.freeze);
        eq.set(shelfDb(k.p[4]), shelfDb(k.p[5]), 2000.0f, 350.0f, 0.707f, fs);
        // ratio knob zones -> s (slope of the gain above threshold) and e (gate depth below it)
        const float x = k.p[6];
        s = 0.0f; e = 0.0f;
        if (x < 0.2f) e = 1.0f - x / 0.2f;
        else if (x < 0.4f) s = -0.5f * (1.0f - (x - 0.2f) / 0.2f);
        else if (x < 0.7f) s = 0.9f * (x - 0.4f) / 0.3f;
        else if (x < 0.85f) s = 0.9f + 0.1f * (x - 0.7f) / 0.15f;
        else s = 1.0f + 1.0f * (x - 0.85f) / 0.15f;
        thrDb = -60.0f + 60.0f * k.p[8];
        sc = k.p[9];
        gAtt = lpCoef(1.0f / (expMap(k.p[3], 0.0005f, 0.2f) * 6.2832f), fs);
        gRel = lpCoef(1.0f / (expMap(k.p[7], 0.01f, 2.0f) * 6.2832f), fs);
        gateTo(k.freeze);
    }
    void process(float inL, float inR, float& wL, float& wR) override
    {
        const float g = gate() * 0.5f;
        float oL, oR;
        if (standalone) { oL = inL; oR = inR; }
        else
        {
            float l = inL * g, r = inR * g;
            for (int i = 0; i < 3; ++i) { l = dif[0][i].run(l); r = dif[1][i].run(r); }
            tk.process(l, r, oL, oR);
            oL *= 1.8f; oR *= 1.8f;
        }
        const float dIn = 0.5f * (std::fabs(inL) + std::fabs(inR)), dOut = 0.5f * (std::fabs(oL) + std::fabs(oR));
        const float d0 = (1.0f - sc) * dIn + sc * dOut;
        det += (d0 > det ? 0.2f : 0.002f) * (d0 - det);
        const float lvl = 20.0f * std::log10(det + 1e-6f);
        const float over = lvl - thrDb;
        float want = 0.0f;
        if (over > 0.0f) want = -s * over; else want = e * 1.5f * over;
        want = clampf(want, -48.0f, 24.0f);
        gdb += (want < gdb ? gAtt : gRel) * (want - gdb);
        const float gl = dbToGain(gdb);
        oL *= gl; oR *= gl;
        eq.run(oL, oR);
        wL = oL * trim; wR = oR * trim;
    }
};

// ------------------------------------------------------------------------------------------------------------------
// 12. SHIMMER: an FDN whose output goes through a feedback delay and two pitch shifters (A and B) back into its input,
//     so every pass climbs. The three band knobs set how much of each band recirculates. PITCH DECAY: the amount of
//     pitch in the tail; past 90 % the pitch is frozen out (the climb stops), past 95 % everything is frozen.
//     p: 1 decay, 2 size, 3 delay, 4 low decay, 5 high decay, 6 pitch A, 7 pitch B, 8 pitch decay, 9 mid decay
// ------------------------------------------------------------------------------------------------------------------
struct Shimmer : Algo
{
    Shimmer() { trim = 0.95f; }
    Ap dif[2][3];
    Tank tk;
    Line fd[2];
    Shifter shA[2], shB[2];
    Bands3 fbBand;
    LP1 dc[2];
    float rA = 2.0f, rB = 2.0f, amt = 1.0f, fbG = 0.5f, dly = 2.0f, lastL = 0.0f, lastR = 0.0f;
    static float centsOf(float x)
    {
        float c = -1200.0f + 3600.0f * x;
        const float snapped = std::round(c / 100.0f) * 100.0f;
        if (std::fabs(c - snapped) < 8.0f) c = snapped;
        return c;
    }
    void alloc() override
    {
        for (auto& c : dif) for (auto& a : c) a.alloc((int)(0.02 * kMaxFs));
        tk.alloc((int)(0.0863 * 1.8 * kMaxFs) + 64);
        fd[0].alloc((int)(0.52 * kMaxFs)); fd[1].alloc((int)(0.52 * kMaxFs));
        for (int c = 0; c < 2; ++c) { shA[c].alloc((int)(0.2 * kMaxFs)); shB[c].alloc((int)(0.2 * kMaxFs)); }
        for (auto& c : dif) for (auto& a : c) add(a); add(tk); add(fd[0]); add(fd[1]); for (int c = 0; c < 2; ++c) { add(shA[c]); add(shB[c]); }
    }
    void prepare(float sampleRate) override
    {
        base(sampleRate);
        tk.setup(tbl::shim, tbl::modHalf, tbl::rates, fs);
        static const float dd[2][3] = { { 4.3f, 7.9f, 13.1f }, { 4.7f, 7.3f, 12.3f } };
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 3; ++i) dif[c][i].set(dd[c][i] * 0.001f * fs, 0.65f);
        fbBand.setup(300.0f, 1500.0f, fs);
        for (int c = 0; c < 2; ++c) { shA[c].setWindow(0.06f * fs); shB[c].setWindow(0.075f * fs); }
        for (auto& d : dc) d.a = lpCoef(25.0f, fs);
    }
    void clear() override
    {
        tk.clear(); for (auto& c : dif) for (auto& a : c) a.clear();
        fd[0].clear(); fd[1].clear();
        for (int c = 0; c < 2; ++c) { shA[c].clear(); shB[c].clear(); dc[c].z = 0.0f; }
        fbBand.clear(); lastL = lastR = 0.0f;
    }
    void control(const Knobs& k, int n) override
    {
        const float dec = k.p[1];
        const bool pitchFrozen = k.p[8] > 0.9f, allFrozen = k.p[8] > 0.95f || k.freeze;
        tk.control(0.5f + 1.1f * k.p[2], allFrozen ? 0.0f : 0.5f + 12.0f * dec * dec, 1.0f, 0.75f, 300.0f, 1500.0f, 0.0009f * fs, n, allFrozen);
        rA = std::pow(2.0f, centsOf(k.p[6]) / 1200.0f); rB = std::pow(2.0f, centsOf(k.p[7]) / 1200.0f);
        amt = pitchFrozen ? 0.0f : clampf(k.p[8] / 0.9f, 0.0f, 1.0f);
        fbG = allFrozen ? 0.0f : 0.25f + 0.45f * dec;
        fbBand.gl = k.p[4]; fbBand.gh = k.p[5]; fbBand.gm = k.p[9];
        dly = clampf(lerpf(1.0f, 400.0f, k.p[3] * k.p[3]) * 0.001f * fs, 2.0f, (float)fd[0].size() - 8.0f);
        gateTo(allFrozen);
    }
    void process(float inL, float inR, float& wL, float& wR) override
    {
        const float g = gate() * 0.5f;
        float l = inL * g + lastL, r = inR * g + lastR;
        for (int i = 0; i < 3; ++i) { l = dif[0][i].run(l); r = dif[1][i].run(r); }
        float oL, oR;
        tk.process(l, r, oL, oR);
        oL *= 1.8f; oR *= 1.8f;
        const float dL = fd[0].tapf(dly), dR = fd[1].tapf(dly);
        fd[0].push(oL); fd[1].push(oR);
        float fL = 0.0f, fR = 0.0f;
        if (amt > 0.0f)
        {
            fL = 0.5f * (shA[0].run(dL, rA) + shB[0].run(dL, rB)) * amt;
            fR = 0.5f * (shA[1].run(dR, rA) + shB[1].run(dR, rB)) * amt;
        }
        else { shA[0].ln.push(dL); shA[1].ln.push(dR); shB[0].ln.push(dL); shB[1].ln.push(dR); }
        fL = fbBand.run(0, fL) * fbG; fR = fbBand.run(1, fR) * fbG;
        lastL = softClip(fL - dc[0].run(fL)); lastR = softClip(fR - dc[1].run(fR));
        wL = oL * trim; wR = oR * trim;
    }
};

}   // namespace sp
