// sp_core.h - Spacez building blocks: delay lines, allpasses, shelving filters, the 3-band reverb network (Tank),
// a pre-delay and a crossfading pitch shifter. No SDK dependency (the tests build it on its own).
//
// SPDX-License-Identifier: MIT
//
// The building blocks follow the ones in Netherworld (the FDN) and Jon Dattorro's "Effect Design Part 1" (JAES 1997, the
// plate); the multiband decay (crossovers at 300 Hz and 1.5 kHz) is how the Eventide manual describes the Space's Hall.
// Realtime: every buffer is allocated once (sized for 96 kHz), nothing allocates in process().

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace sp {

constexpr float kPi = 3.14159265358979f;
constexpr double kMaxFs = 96000.0;
constexpr int kCtl = 32;                       // control step (samples)

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float softClip(float x)                 // cubic, saturates at +-1 for |x| >= 1.5
{
    if (x > 1.5f) return 1.0f;
    if (x < -1.5f) return -1.0f;
    return x - (4.0f / 27.0f) * x * x * x;
}
inline float lpCoef(float hz, float fs) { return 1.0f - std::exp(-2.0f * kPi * clampf(hz, 1.0f, 0.45f * fs) / fs); }
inline float dbToGain(float db) { return std::pow(10.0f, db * 0.05f); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float expMap(float x, float lo, float hi) { return lo * std::pow(hi / lo, clampf(x, 0.0f, 1.0f)); }

struct Rng
{
    uint32_t s;
    explicit Rng(uint32_t seed = 1) : s(seed ? seed : 1u) {}
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }
    float bi() { return uni() * 2.0f - 1.0f; }
};

// Sine oscillator by rotation (no sin() per sample); renormalise at control rate.
struct Osc
{
    float s = 0.0f, c = 1.0f, ws = 0.0f, wc = 1.0f;
    void setHz(float hz, float fs) { const float w = 2.0f * kPi * hz / fs; ws = std::sin(w); wc = std::cos(w); }
    void phase(float p) { s = std::sin(p); c = std::cos(p); }
    float step() { const float ns = s * wc + c * ws, nc = c * wc - s * ws; s = ns; c = nc; return s; }
    void renorm() { const float g = 1.5f - 0.5f * (s * s + c * c); s *= g; c *= g; }
};

struct LP1
{
    float z = 0.0f, a = 1.0f;
    float run(float x) { z += a * (x - z); return z; }
};

// Power-of-two ring. tap(d) = the sample pushed d steps ago (d >= 1) when read before this step's push.
struct Line
{
    std::vector<float> b;
    int mask = 0, w = 0;
    bool dirty = false;      // written since it was last cleared: a clean line is not cleared again
    size_t cc = 0;           // progress of clearSome()
    void alloc(int minSize) { int n = 16; while (n < minSize) n <<= 1; b.assign((size_t)n, 0.0f); mask = n - 1; w = 0; dirty = false; cc = 0; }
    void clear() { if (dirty) { std::fill(b.begin(), b.end(), 0.0f); dirty = false; cc = 0; } w = 0; }
    // Clears up to n more samples; true when the whole line is clean. Used to empty idle algorithms a little at a time.
    bool clearSome(size_t n)
    {
        if (!dirty) return true;
        const size_t e = std::min(cc + n, b.size());
        std::fill(b.begin() + (std::ptrdiff_t)cc, b.begin() + (std::ptrdiff_t)e, 0.0f);
        cc = e;
        if (cc < b.size()) return false;
        cc = 0; dirty = false; w = 0;
        return true;
    }
    int size() const { return mask + 1; }
    void push(float x) { b[(size_t)w] = x; w = (w + 1) & mask; dirty = true; }
    float tap(int d) const { return b[(size_t)((w - d) & mask)]; }
    float tapf(float d) const
    {
        const int i = (int)d;
        const float f = d - (float)i;
        const float a = tap(i);
        return a + (tap(i + 1) - a) * f;
    }
};

// Schroeder allpass on a Line (fractional delay allowed).
struct Ap
{
    Line ln;
    float d = 1.0f, g = 0.5f;
    void alloc(int n) { ln.alloc(n + 4); }
    void set(float delay, float gain) { d = clampf(delay, 1.0f, (float)ln.size() - 3.0f); g = gain; }
    float run(float x) { const float z = ln.tapf(d); const float v = x + g * z; ln.push(v); return z - g * v; }
    float runAt(float x, float delay) { const float z = ln.tapf(delay); const float v = x + g * z; ln.push(v); return z - g * v; }
    void clear() { ln.clear(); }
    void lines(std::vector<Line*>& v) { v.push_back(&ln); }
};

// Simper state-variable filter, coefficients at control rate.
struct Svf
{
    float a1 = 1.0f, a2 = 0.0f, a3 = 0.0f, k = 1.4f, ic1 = 0.0f, ic2 = 0.0f, v1 = 0.0f;
    void set(float fc, float q, float fs)
    {
        const float g = std::tan(kPi * clampf(fc, 10.0f, 0.45f * fs) / fs);
        k = 1.0f / q;
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    float lp(float v0)
    {
        const float v3 = v0 - ic2;
        v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
        return v2;
    }
    float bp(float v0) { lp(v0); return v1; }
    float hp(float v0) { const float l = lp(v0); return v0 - k * v1 - l; }
    void clear() { ic1 = ic2 = v1 = 0.0f; }
};

// RBJ biquad (transposed direct form II): shelves and a peak.
struct Bq
{
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f, z1 = 0.0f, z2 = 0.0f;
    void clear() { z1 = z2 = 0.0f; }
    float run(float x) { const float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void norm(float c0, float c1, float c2, float d0, float d1, float d2)
    {
        const float i = 1.0f / d0;
        b0 = c0 * i; b1 = c1 * i; b2 = c2 * i; a1 = d1 * i; a2 = d2 * i;
    }
    void lowShelf(float hz, float db, float q, float fs)
    {
        const float A = std::pow(10.0f, db / 40.0f), w = 2.0f * kPi * clampf(hz, 10.0f, 0.45f * fs) / fs;
        const float cs = std::cos(w), al = std::sin(w) / (2.0f * q), sa = 2.0f * std::sqrt(A) * al;
        norm(A * ((A + 1) - (A - 1) * cs + sa), 2 * A * ((A - 1) - (A + 1) * cs), A * ((A + 1) - (A - 1) * cs - sa),
             (A + 1) + (A - 1) * cs + sa, -2 * ((A - 1) + (A + 1) * cs), (A + 1) + (A - 1) * cs - sa);
    }
    void highShelf(float hz, float db, float q, float fs)
    {
        const float A = std::pow(10.0f, db / 40.0f), w = 2.0f * kPi * clampf(hz, 10.0f, 0.45f * fs) / fs;
        const float cs = std::cos(w), al = std::sin(w) / (2.0f * q), sa = 2.0f * std::sqrt(A) * al;
        norm(A * ((A + 1) + (A - 1) * cs + sa), -2 * A * ((A - 1) + (A + 1) * cs), A * ((A + 1) + (A - 1) * cs - sa),
             (A + 1) - (A - 1) * cs + sa, 2 * ((A - 1) - (A + 1) * cs), (A + 1) - (A - 1) * cs - sa);
    }
    void peak(float hz, float db, float q, float fs)
    {
        const float A = std::pow(10.0f, db / 40.0f), w = 2.0f * kPi * clampf(hz, 10.0f, 0.45f * fs) / fs;
        const float cs = std::cos(w), al = std::sin(w) / (2.0f * q);
        norm(1 + al * A, -2 * cs, 1 - al * A, 1 + al / A, -2 * cs, 1 - al / A);
    }
};

// Stereo low shelf (350 Hz) + high shelf (at hiHz) with a cache, so coefficients are only recomputed on a change.
struct ShelfPair
{
    Bq lo[2], hi[2];
    float lastLo = 1e9f, lastHi = 1e9f, lastF = 0.0f, lastQ = 0.0f;
    bool flat = true;
    void clear() { for (auto& b : lo) b.clear(); for (auto& b : hi) b.clear(); }
    void set(float loDb, float hiDb, float hiHz, float loHz, float q, float fs)
    {
        if (loDb == lastLo && hiDb == lastHi && hiHz == lastF && q == lastQ) return;
        lastLo = loDb; lastHi = hiDb; lastF = hiHz; lastQ = q;
        flat = std::fabs(loDb) < 0.05f && std::fabs(hiDb) < 0.05f;
        for (int c = 0; c < 2; ++c) { lo[c].lowShelf(loHz, loDb, q, fs); hi[c].highShelf(hiHz, hiDb, q, fs); }
    }
    void run(float& l, float& r)
    {
        if (flat) return;
        l = hi[0].run(lo[0].run(l)); r = hi[1].run(lo[1].run(r));
    }
};

// Three complementary bands (low | mid | high) with per-band gain, for a stereo pair.
struct Bands3
{
    LP1 a[2], b[2];
    float gl = 1.0f, gm = 1.0f, gh = 1.0f;
    void setup(float fLo, float fHi, float fs) { for (int c = 0; c < 2; ++c) { a[c].a = lpCoef(fLo, fs); b[c].a = lpCoef(fHi, fs); } }
    void clear() { for (int c = 0; c < 2; ++c) a[c].z = b[c].z = 0.0f; }
    float run(int c, float x)
    {
        const float lo = a[c].run(x), lh = b[c].run(x);
        return gl * lo + gm * (lh - lo) + gh * (x - lh);
    }
};

inline void hadamard8(float* v)
{
    for (int h = 1; h < 8; h <<= 1)
        for (int i = 0; i < 8; i += h * 2)
            for (int j = i; j < i + h; ++j) { const float a = v[j], b = v[j + h]; v[j] = a + b; v[j + h] = a - b; }
    for (int i = 0; i < 8; ++i) v[i] *= 0.35355339f;
}

// 8-line feedback delay network with a 3-band decay (low | mid | high, crossovers fLo and fHi), orthogonal Hadamard
// feedback (lossless when every band gain is 1), optional modulation of the lines.
struct Tank
{
    Line ln[8];
    float baseMs[8] = {};
    float cur[8] = {}, inc[8] = {};
    float gLo[8] = {}, gMid[8] = {}, gHi[8] = {};
    float s1[8] = {}, s2[8] = {};
    float a1 = 0.05f, a2 = 0.2f;
    bool modOn[8] = {};
    float baseHz[8] = {};
    Osc lfo[8];
    float modDepth = 0.0f, rateScale = 1.0f;
    int maxLen = 0;
    float fs = 48000.0f;

    void alloc(int maxSamples) { maxLen = maxSamples; for (auto& l : ln) l.alloc(maxSamples + 8); }
    void setup(const float* ms, const bool* mod, const float* rates, float sampleRate)
    {
        fs = sampleRate;
        for (int i = 0; i < 8; ++i)
        {
            baseMs[i] = ms[i]; modOn[i] = mod[i]; baseHz[i] = rates[i];
            lfo[i].setHz(rates[i], fs); lfo[i].phase(1.1f * (float)i);
            cur[i] = clampf(ms[i] * 0.001f * fs, 4.0f, (float)maxLen - 4.0f); inc[i] = 0.0f;
            gLo[i] = gMid[i] = gHi[i] = 0.0f;
        }
        rateScale = 1.0f;
    }
    void clear() { for (auto& l : ln) l.clear(); for (int i = 0; i < 8; ++i) s1[i] = s2[i] = 0.0f; }
    // Rough size of the loudest resonance of this tank for a given size and RT60 (1 = no build-up). Used to keep a
    // feedback path around the tank below a loop gain of 1: a lossless (infinite) tank has no limit, so it gets 1000.
    float peakGain(float size, float rt) const
    {
        if (rt <= 0.0f) return 1000.0f;
        float shortest = baseMs[0];                  // the shortest line loses the least per pass: it sets the peak
        for (int i = 1; i < 8; ++i) shortest = std::min(shortest, baseMs[i]);
        const float g = std::pow(10.0f, -3.0f * shortest * 0.001f * size / rt);
        return 1.0f / std::max(0.01f, 1.0f - g);
    }
    void lines(std::vector<Line*>& v) { for (auto& l : ln) v.push_back(&l); }
    void setRate(float scale)
    {
        if (scale == rateScale) return;
        rateScale = scale;
        for (int i = 0; i < 8; ++i) lfo[i].setHz(baseHz[i] * scale, fs);
    }
    // size: length scale. rt: mid-band RT60 in seconds (<= 0: infinite). loR / hiR: low / high band RT60 relative to rt.
    // hold: lossless freeze (all gains 1). n: samples until the new lengths are reached.
    void control(float size, float rt, float loR, float hiR, float fLo, float fHi, float modSamples, int n, bool hold = false)
    {
        modDepth = modSamples;
        const float lim = (float)maxLen - 2.0f * modSamples - 4.0f;
        a1 = lpCoef(fLo, fs); a2 = lpCoef(fHi, fs);
        for (int i = 0; i < 8; ++i)
        {
            const float t = clampf(baseMs[i] * 0.001f * size * fs, 4.0f, lim);
            inc[i] = (t - cur[i]) / (float)n;
            if (hold || rt <= 0.0f) { gLo[i] = gMid[i] = gHi[i] = 1.0f; }
            else
            {
                const float k = -3.0f * t / (rt * fs);
                gMid[i] = std::pow(10.0f, k);
                gLo[i] = std::pow(10.0f, k / std::max(0.05f, loR));
                gHi[i] = std::pow(10.0f, k / std::max(0.05f, hiR));
            }
            if (modOn[i]) lfo[i].renorm();
        }
    }
    void process(float inL, float inR, float& oL, float& oR)
    {
        float v[8];
        for (int i = 0; i < 8; ++i)
        {
            cur[i] += inc[i];
            const float d = modOn[i] && modDepth > 0.0f ? cur[i] + modDepth * (1.0f + lfo[i].step()) : cur[i];
            v[i] = ln[i].tapf(d);
        }
        oL = (v[0] - v[2] + v[4] - v[6] + 0.5f * (v[1] + v[7])) * 0.42f;
        oR = (v[1] - v[3] + v[5] - v[7] + 0.5f * (v[0] + v[6])) * 0.42f;
        for (int i = 0; i < 8; ++i)
        {
            s1[i] += a1 * (v[i] - s1[i]);
            s2[i] += a2 * (v[i] - s2[i]);
            v[i] = gLo[i] * s1[i] + gMid[i] * (s2[i] - s1[i]) + gHi[i] * (v[i] - s2[i]);
        }
        hadamard8(v);
        v[0] += inL; v[2] -= inL; v[4] += inL; v[6] -= inL;
        v[1] += inR; v[3] += inR; v[5] -= inR; v[7] -= inR;
        for (int i = 0; i < 8; ++i) ln[i].push(v[i]);
    }
};

// Stereo pre-delay with a smoothed time (no clicks when the knob moves).
struct Pre
{
    Line l[2];
    float d = 1.0f, target = 1.0f, a = 0.01f;
    void alloc(int maxSamples) { l[0].alloc(maxSamples + 8); l[1].alloc(maxSamples + 8); }
    void prepare(float fs) { a = lpCoef(6.0f, fs) * kCtl; a = a > 1.0f ? 1.0f : a; }
    void clear() { l[0].clear(); l[1].clear(); }
    void lines(std::vector<Line*>& v) { v.push_back(&l[0]); v.push_back(&l[1]); }
    void setMs(float ms, float fs) { target = clampf(ms * 0.001f * fs, 1.0f, (float)l[0].size() - 6.0f); }
    void ctl() { d += a * (target - d); }
    void run(float& x, float& y)
    {
        l[0].push(x); l[1].push(y);
        x = l[0].tapf(d); y = l[1].tapf(d);
    }
};

// Pitch shifter: two read heads crossfaded over a window (one voice, one channel).
struct Shifter
{
    Line ln;
    float phi = 0.0f, win = 2400.0f;
    void alloc(int maxWin) { ln.alloc(maxWin + 8); }
    void clear() { ln.clear(); phi = 0.0f; }
    void lines(std::vector<Line*>& v) { v.push_back(&ln); }
    void setWindow(float samples) { win = std::max(64.0f, std::min((float)ln.size() - 8.0f, samples)); }
    float run(float x, float ratio)
    {
        ln.push(x);
        const float p2 = phi + 0.5f - std::floor(phi + 0.5f);
        const float s1 = std::sin(kPi * phi), s2 = std::sin(kPi * p2);
        const float y = s1 * s1 * ln.tapf(1.0f + phi * win) + s2 * s2 * ln.tapf(1.0f + p2 * win);
        phi += (1.0f - ratio) / win;
        phi -= std::floor(phi);
        return y;
    }
};

}   // namespace sp
