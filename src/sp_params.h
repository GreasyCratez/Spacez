// sp_params.h - parameter order and the per-algorithm names / value texts of the ten knobs. No SDK dependency.
//
// SPDX-License-Identifier: MIT
//
// Parameter order is permanent once released: append new parameters at the end, never insert.
// The ten knobs (parameters 2..11) mean something different in each algorithm; the value text on the MPC shows the
// algorithm's own name for the knob ("Wobble 40%"). Names are ours (generic), the controls follow the manual's lists.

#pragma once

#include "sp_algos.h"

#include <cstdio>
#include <string>

namespace spp {

enum ParamIndex
{
    kLevel = 0,   // output level, dB (parameter 0 is nudged by the host on load: harmless)
    kAlgo,        // algorithm 0..11
    kMix,         // knob slot 0
    kDecay,       // slot 1
    kSize,        // slot 2
    kDelay,       // slot 3
    kLow,         // slot 4
    kHigh,        // slot 5
    kKnob7,       // slot 6
    kKnob8,       // slot 7
    kKnob9,       // slot 8
    kKnob10,      // slot 9
    kFreeze,      // freezes the reverb tail (FDN, plate and spring algorithms)
    kActive,      // on = effect; off = bypass with trails
    kNumParams
};

static const char* const kAlgoNames[sp::kNumAlgos] = { "Hall", "Room", "Plate", "Spring", "Dual", "Reverse", "ModEcho",
                                                       "Abyss", "Mangle", "TremVerb", "Dynamic", "Shimmer" };

static const char* const kKnobNames[sp::kNumAlgos][10] = {
    { "Mix", "Decay", "Size", "PreDly", "Low", "High", "LoDcy", "HiDcy", "Mod", "Mid" },              // Hall
    { "Mix", "Decay", "Size", "PreDly", "LoShlf", "HiShlf", "Early", "Diffus", "Mod", "HiFreq" },     // Room
    { "Mix", "Decay", "Size", "PreDly", "LoDamp", "HiDamp", "Dist", "Diffus", "Mod", "Tone" },        // Plate
    { "Mix", "Decay", "Tens", "Spring", "LoDamp", "HiDamp", "Trem", "TrmRt", "Mod", "Reson" },        // Spring
    { "Mix", "A Dcy", "Size", "A Pre", "A Tone", "B Tone", "B Dcy", "B Pre", "A/B", "Reson" },        // Dual
    { "Mix", "Window", "Size", "Fdbk", "Low", "High", "Late", "Diffus", "Mod", "Contur" },            // Reverse
    { "Mix", "Decay", "Size", "Echo", "Low", "High", "E Fdbk", "M Rate", "FxMix", "E Tone" },         // ModEcho
    { "Mix", "Gravity", "Size", "PreDly", "Low", "High", "MDepth", "M Rate", "Fdbk", "Reson" },       // Abyss
    { "Mix", "Decay", "Size", "PreDly", "Low", "High", "Drive", "Output", "Wobble", "Mid" },          // Mangle
    { "Mix", "Decay", "Size", "PreDly", "Low", "High", "Shape", "Speed", "Depth", "HiFreq" },         // TremVerb
    { "Mix", "Decay", "Size", "Attack", "Low", "High", "Ratio", "Release", "Thresh", "SChain" },      // Dynamic
    { "Mix", "Decay", "Size", "Delay", "LoDcy", "HiDcy", "PitchA", "PitchB", "PtchDk", "MidDcy" },    // Shimmer
};

static const char* const kShapes[10] = { "Sine", "Tri", "Peak", "Random", "Ramp", "Square", "S&H", "Env", "ADSR", "Manual" };

// A program = one algorithm and its ten knobs (plain values 0..100, Mix first).
// lvl = the program's Level in dB (0.2.1: Mangle, Cathedral and Fifths Above are trimmed to sit inside the level-match window)
struct Program { const char* name; int algo; float k[10]; float lvl = 0.0f; };
static const Program kPrograms[] = {
            // name          algo        mix  p1  p2  p3  p4  p5  p6  p7  p8  p9
            { "Hall",        sp::kHall,    { 35, 55, 60,  5, 50, 50, 50, 50, 30, 50 } },
            { "Room",        sp::kRoom,    { 30, 35, 40,  0, 50, 50, 50, 60, 20, 50 } },
            { "Plate",       sp::kPlate,   { 35, 50, 50,  0, 50, 60, 40, 60, 20, 55 } },
            { "Spring",      sp::kSpring,  { 35, 45, 50, 35, 50, 60, 30, 40, 20, 30 } },
            { "Dual",        sp::kDual,    { 35, 50, 50,  5, 50, 50, 60,  0, 50, 20 } },
            { "Reverse",     sp::kReverse, { 40, 52, 30, 20, 50, 50, 20, 60,  0, 30 } },
            { "ModEcho",     sp::kModEcho, { 35, 60, 50, 40, 50, 50, 40, 30, 20, 50 } },
            { "Abyss",       sp::kBlackhole, { 50, 70, 70, 10, 50, 50, 40, 30, 40, 30 } },
            { "Mangle",      sp::kMangled, { 35, 40, 40,  0, 50, 50, 70, 50, 30, 50 }, -4.5f },
            { "TremVerb",    sp::kTremolo, { 40, 55, 60,  5, 50, 50,  5, 40, 60, 50 } },
            { "Dynamic",     sp::kDyna,    { 40, 55, 55, 10, 50, 50, 55, 40, 50,  0 } },
            { "Shimmer",     sp::kShimmer, { 45, 60, 60,  0, 60, 80, 67, 66, 80, 70 } },
            // a few that show what the algorithms can do
            { "Cathedral",   sp::kHall,    { 40, 85, 90, 25, 60, 40, 70, 30, 40, 50 }, -4.0f },
            { "Tight Booth", sp::kRoom,    { 25, 15, 15,  0, 50, 45, 30, 70, 10, 40 } },
            { "Surf Tank",   sp::kSpring,  { 45, 55, 60, 70, 45, 70, 55, 45, 40, 60 } },
            { "Rush",        sp::kReverse, { 55, 60, 40, 45, 50, 50, 25, 70, 10, 30 } },
            { "Event Horizon", sp::kBlackhole, { 60, 25, 70, 20, 50, 50, 50, 25, 55, 40 } },
            { "Fifths Above", sp::kShimmer, { 50, 70, 65,  0, 55, 85, 69, 78, 75, 65 }, -4.0f },
};

inline std::string secs(double s)
{
    char b[32];
    if (s < 1.0) std::snprintf(b, sizeof b, "%.0f ms", s * 1000.0);
    else std::snprintf(b, sizeof b, s < 10.0 ? "%.2f s" : "%.1f s", s);
    return b;
}

// slot 0..9, x 0..1 -> "Name value"
inline std::string knobText(int algo, int slot, float x)
{
    using namespace sp;
    algo = algo < 0 ? 0 : (algo >= kNumAlgos ? kNumAlgos - 1 : algo);
    const std::string name = kKnobNames[algo][slot];
    char b[40];
    auto pct = [&](float v) { std::snprintf(b, sizeof b, "%d%%", (int)std::lround(v * 100.0f)); return std::string(b); };
    auto dbs = [&](float v) { if (v < 0.01f) return std::string("Off"); std::snprintf(b, sizeof b, "%+.0f dB", (double)(v - 0.5f) * 40.0); return std::string(b); };
    auto shelf = [&](float v) { std::snprintf(b, sizeof b, "%+.1f dB", (double)(v - 0.5f) * 30.0); return std::string(b); };
    auto bipolar = [&](float v) { std::snprintf(b, sizeof b, "%+d", (int)std::lround((v - 0.5f) * 200.0f)); return std::string(b); };
    std::string v;
    auto decayText = [&](float d) { return d >= 0.99f ? std::string("INF") : secs(rtOf(d)); };
    switch (slot)
    {
        case 0: v = pct(x); break;
        case 1:
            if (algo == kReverse) v = secs(0.08 * std::pow(37.5, (double)x));
            else if (algo == kBlackhole) v = x < 0.5f ? "Inverse " + pct((0.5f - x) * 2.0f) : (x >= 0.99f ? std::string("INF") : "Regular " + pct((x - 0.5f) * 2.0f));
            else if (algo == kMangled) v = pct(x);
            else if (algo == kShimmer) v = pct(x);
            else v = decayText(x);
            break;
        case 2:
            if (algo == kSpring) v = pct(x); else v = pct(x);
            break;
        case 3:
            if (algo == kSpring) { std::snprintf(b, sizeof b, "%.1f", 1.0 + 2.0 * (double)x); v = b; }
            else if (algo == kReverse) v = pct(x * 0.85f / 0.85f);
            else if (algo == kModEcho) v = secs(lerpf(0.02f, 1.0f, std::pow(x, 1.4f)));
            else if (algo == kDyna) v = secs(expMap(x, 0.0005f, 0.2f));
            else if (algo == kShimmer) v = secs(lerpf(1.0f, 400.0f, x * x) * 0.001f);
            else v = secs(preMs(x) * 0.001f);
            break;
        case 4:
            if (algo == kHall || algo == kMangled || algo == kTremolo || algo == kDyna || algo == kBlackhole || algo == kModEcho) v = (algo == kHall || algo == kTremolo) ? dbs(x) : shelf(x);
            else if (algo == kRoom || algo == kReverse) v = shelf(x);
            else if (algo == kShimmer || algo == kPlate || algo == kSpring || algo == kDual) v = pct(x);
            else v = pct(x);
            break;
        case 5:
            if (algo == kHall || algo == kTremolo) v = dbs(x);
            else if (algo == kRoom || algo == kReverse || algo == kMangled || algo == kDyna || algo == kBlackhole || algo == kModEcho) v = shelf(x);
            else v = pct(x);
            break;
        case 6:
            if (algo == kTremolo) v = kShapes[(int)std::min(9.0f, std::floor(x * 10.0f))];
            else if (algo == kShimmer) { std::snprintf(b, sizeof b, "%+.0f ct", (double)(-1200.0f + 3600.0f * x)); v = b; }
            else if (algo == kDual) v = pct(x);
            else if (algo == kHall) v = bipolar(x);
            else v = pct(x);
            break;
        case 7:
            if (algo == kShimmer) { std::snprintf(b, sizeof b, "%+.0f ct", (double)(-1200.0f + 3600.0f * x)); v = b; }
            else if (algo == kTremolo || algo == kSpring) { std::snprintf(b, sizeof b, "%.1f Hz", (double)expMap(x, algo == kSpring ? 0.5f : 0.2f, algo == kSpring ? 12.0f : 20.0f)); v = b; }
            else if (algo == kModEcho || algo == kBlackhole) { std::snprintf(b, sizeof b, "%.2f Hz", (double)(algo == kModEcho ? expMap(x, 0.05f, 10.0f) : 0.4f + 8.0f * x)); v = b; }
            else if (algo == kHall) v = bipolar(x);
            else if (algo == kDyna) v = secs(expMap(x, 0.01f, 2.0f));
            else v = pct(x);
            break;
        case 8:
            if (algo == kShimmer) v = x > 0.95f ? "Freeze" : (x > 0.9f ? "Pitch freeze" : pct(x / 0.9f));
            else if (algo == kModEcho) v = x < 0.34f ? "Sweep " + pct(x / 0.34f) : (x < 0.67f ? "Flange " + pct((x - 0.34f) / 0.33f) : "Chorus " + pct((x - 0.67f) / 0.33f));
            else if (algo == kTremolo) v = x < 0.5f ? "Mono " + pct(x * 2.0f) : "Stereo " + pct((x - 0.5f) * 2.0f);
            else if (algo == kDyna) { std::snprintf(b, sizeof b, "%.0f dB", (double)(-60.0f + 60.0f * x)); v = b; }
            else if (algo == kDual) v = x < 0.02f ? "A" : (x > 0.98f ? "B" : pct(x));
            else v = pct(x);
            break;
        case 9:
            if (algo == kRoom || algo == kTremolo) { std::snprintf(b, sizeof b, "%.1f kHz", (double)expMap(x, 1500.0f, 12000.0f) * 0.001); v = b; }
            else if (algo == kHall || algo == kMangled) v = dbs(x);
            else v = pct(x);
            break;
        default: v = pct(x); break;
    }
    return name + " " + v;
}

}   // namespace spp
