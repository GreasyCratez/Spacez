// Spacez.cpp - Spacez: twelve reverb algorithms in the style of the Eventide Space pedal, for standalone MPCs.
//
// SPDX-License-Identifier: MIT
//
// The DSP lives in src/sp_engine.h (one running algorithm, crossfaded when you change it) and src/sp_algos.h (the twelve
// algorithms), the parameter order and the per-algorithm knob names in src/sp_params.h. This file is the thin shell:
// parameters, value texts, programs, and the audio-thread hand-off.
//
// Ten knobs (Mix, Decay, Size, Delay, Low, High, Knob 7..10) mean something different in every algorithm; the value
// text shows the algorithm's own name for a knob ("Wobble 40%"). Freeze holds the reverb tail, Active off bypasses the
// effect but lets the tail ring out.
//
// Threads (the Netherworld / MoodRing 0.1.3 rules): Spacez never calls the host and never writes its own parameters.
// prepare()/reset() may arrive on the UI thread while process() runs, so they only raise a flag; the engine is prepared /
// reset at the start of the next block, on the audio thread.
// MIDI: the MPC gives effects no MIDI, so there is no MIDI code.

#include "mpc_plugin.h"
#include "gc_preset_report.h"   // the MPC's knobs follow a preset pick
#include "sp_engine.h"
#include "sp_params.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace spp;

class Spacez : public mpc::Plugin
{
public:
    Spacez() : mpc::Plugin(makeInfo())
    {
        addParam(mpc::floatParam("level", "Level", -24.0f, 6.0f, 0.0f, "dB", 1));
        std::vector<std::string> names(kAlgoNames, kAlgoNames + sp::kNumAlgos);
        addParam(mpc::choiceParam("algo", "Algorithm", names, 0));
        knob("mix", "Mix", 35);
        knob("decay", "Decay", 50);
        knob("size", "Size", 50);
        knob("delay", "Delay", 0);
        knob("low", "Low", 50);
        knob("high", "High", 50);
        knob("knob7", "Knob 7", 50);
        knob("knob8", "Knob 8", 50);
        knob("knob9", "Knob 9", 50);
        knob("knob10", "Knob 10", 50);
        addParam(mpc::boolParam("freeze", "Freeze", false));
        addParam(mpc::boolParam("active", "Active", true));
        if (numParams() != kNumParams) mpc::log("Spacez: parameter count mismatch");
        addPrograms();
    }

    void prepare(double sampleRate, int /*maxBlockSize*/) override
    {
        pendingFs_.store(sampleRate > 1000.0 ? sampleRate : 48000.0, std::memory_order_release);
        resetPending_.store(true, std::memory_order_release);
    }

    void reset() override { resetPending_.store(true, std::memory_order_release); }

    void process(mpc::ProcessContext& ctx) override
    {
        const double newFs = pendingFs_.exchange(0.0, std::memory_order_acq_rel);
        if (newFs > 0.0 && newFs != fs_) { fs_ = newFs; engine_.prepare((float)fs_); }
        if (resetPending_.exchange(false, std::memory_order_acq_rel)) engine_.reset();

        sp::Settings s;
        s.algo = getInt(kAlgo);
        for (int i = 0; i < 10; ++i) s.p[i] = get(kMix + i) * 0.01f;
        s.levelDb = get(kLevel);
        s.freeze = getBool(kFreeze);
        s.active = getBool(kActive);
        engine_.set(s);

        const int n = ctx.numFrames;
        const float* inL = ctx.inputs[0];
        const float* inR = ctx.numInputs > 1 ? ctx.inputs[1] : ctx.inputs[0];
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        engine_.process(inL, inR, outL, outR, n);
    }

    bool formatValue(int index, float v, std::string& out) override
    {
        char buf[32];
        if (index >= kMix && index <= kKnob10)
        {
            out = knobText(getInt(kAlgo), index - kMix, v * 0.01f);
            return true;
        }
        if (index == kFreeze || index == kActive) return false;
        (void)buf;
        return false;
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Spacez";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('S', 'p', 'c', 'z');   // == "uid" in plugin.json
        i.version = 1000;
        i.isInstrument = false;
        i.numInputs = 2;
        i.numOutputs = 2;
        i.sendsMidi = false;
        i.wantsMidi = false;
        i.tailSamples = 0;     // reverb tails ring on
        return i;
    }

    void knob(const char* id, const char* name, float def) { addParam(mpc::floatParam(id, name, 0.0f, 100.0f, def, "%", 0)); }

    // A program = one algorithm and its ten knobs (plain values, in parameter order).
    void addPrograms()
    {
        for (const Program& p : kPrograms)
        {
            std::vector<float> v((size_t)numParams());
            for (int i = 0; i < numParams(); ++i) v[(size_t)i] = param(i).def;
            v[(size_t)kAlgo] = (float)p.algo;
            for (int i = 0; i < 10; ++i) v[(size_t)(kMix + i)] = p.k[i];
            v[(size_t)kLevel] = p.lvl;
            addProgram(p.name, v);
        }
    }

    sp::Engine engine_;
    double fs_ = 48000.0;
    std::atomic<double> pendingFs_{ 48000.0 };
    std::atomic<bool> resetPending_{ true };
};

GC_PLUGIN_ENTRY(Spacez)
