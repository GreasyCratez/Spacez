// sp_engine.h - Spacez engine: the twelve algorithms, one running at a time (a short crossfade when it changes), the
// ten knobs smoothed at control rate, mix, Active (bypass with trails) and Level. No SDK dependency.
//
// SPDX-License-Identifier: MIT
//
//   in L/R ── active gate ──┬── algorithm (100 % wet) ── wet trim ──┐
//                           └── dry (or the Spring's tremolo dry) ──┴─ MIX ── level ── safety clip ── out
//
// Every 32 samples: smooth the knobs, run control() of the algorithm(s). Realtime: no allocation after the constructor
// (the algorithms size their buffers for 96 kHz in alloc()).

#pragma once

#include "sp_algos.h"

#include <memory>

namespace sp {

struct Settings
{
    int algo = kHall;
    float p[10] = { 0.35f, 0.5f, 0.5f, 0.0f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f };   // p[0] = mix
    float levelDb = 0.0f;
    bool freeze = false, active = true;
};

class Engine
{
public:
    Engine()
    {
        algos_[kHall] = std::make_unique<Hall>();
        algos_[kRoom] = std::make_unique<Room>();
        algos_[kPlate] = std::make_unique<Plate>();
        algos_[kSpring] = std::make_unique<Spring>();
        algos_[kDual] = std::make_unique<Dual>();
        algos_[kReverse] = std::make_unique<Reverse>();
        algos_[kModEcho] = std::make_unique<ModEcho>();
        algos_[kBlackhole] = std::make_unique<Blackhole>();
        algos_[kMangled] = std::make_unique<Mangled>();
        algos_[kTremolo] = std::make_unique<Tremolo>();
        algos_[kDyna] = std::make_unique<Dyna>();
        algos_[kShimmer] = std::make_unique<Shimmer>();
        for (auto& a : algos_) a->alloc();
        prepare(48000.0f);
    }

    Algo& algo(int i) { return *algos_[(size_t)i]; }

    void prepare(float fs)
    {
        fs_ = fs;
        for (auto& a : algos_) a->prepare(fs);
        smA_ = 1.0f - std::exp(-(float)kCtl / (0.025f * fs));
        actA_ = lpCoef(8.0f, fs);
        fadeStep_ = 1.0f / (0.06f * fs);
        reset();
    }

    // Only the algorithm in use is cleared at once; the others are emptied a slice per control step in the background
    // (clearing all twelve in one block is megabytes of memory writes: a dropout on the MPC).
    void reset()
    {
        cur_ = want_; prev_ = -1; fade_ = 1.0f; first_ = true; actG_ = target_.active ? 1.0f : 0.0f;
        dcL_ = dcR_ = 0.0f;
        for (int i = 0; i < kNumAlgos; ++i) { if (i == cur_) { algos_[(size_t)i]->clear(); dirty_[i] = false; } else dirty_[i] = true; }
    }

    void set(const Settings& s) { target_ = s; want_ = s.algo; }

    void process(const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        int pos = 0;
        while (pos < n)
        {
            const int m = std::min(kCtl, n - pos);
            control(m);
            for (int i = 0; i < m; ++i)
            {
                const float xl = inL[pos + i], xr = inR[pos + i];
                actG_ += actA_ * ((target_.active ? 1.0f : 0.0f) - actG_);
                const float gl = xl * actG_, gr = xr * actG_;
                float wl = 0.0f, wr = 0.0f;
                Algo& a = *algos_[(size_t)cur_];
                a.dryL = xl; a.dryR = xr;
                a.process(gl, gr, wl, wr);
                float dl = a.replacesDry ? a.dryL : xl, dr = a.replacesDry ? a.dryR : xr;
                if (prev_ >= 0)
                {
                    float pl = 0.0f, pr = 0.0f;
                    algos_[(size_t)prev_]->process(0.0f, 0.0f, pl, pr);
                    const float f = fade_;
                    wl = wl * f + pl * (1.0f - f); wr = wr * f + pr * (1.0f - f);
                    fade_ += fadeStep_;
                    if (fade_ >= 1.0f) { prev_ = -1; fade_ = 1.0f; }
                }
                const float mix = clampf(sm_[0], 0.0f, 1.0f);
                const float dryG = 1.0f - mix * actG_;
                dcL_ += dcA_ * (wl - dcL_); dcR_ += dcA_ * (wr - dcR_);    // 5 Hz DC blocker on the wet signal only
                wl -= dcL_; wr -= dcR_;
                const float ol = (dl * dryG + wl * mix) * lvl_, orr = (dr * dryG + wr * mix) * lvl_;
                outL[pos + i] = clip(ol); outR[pos + i] = clip(orr);
            }
            pos += m;
        }
    }

private:
    // transparent below +-0.9, then a smooth knee to +-1.2 (a safety net, not a sound)
    static float clip(float x)
    {
        const float a = std::fabs(x);
        if (a < 0.9f) return x;
        const float t = std::min(1.0f, (a - 0.9f) / 0.6f);
        const float y = 0.9f + 0.3f * (t - 0.5f * t * t) * 1.0f;
        return x < 0.0f ? -y : y;
    }

    void control(int n)
    {
        if (first_) { for (int i = 0; i < 10; ++i) sm_[i] = target_.p[i]; first_ = false; dcA_ = lpCoef(5.0f, fs_); }
        for (int i = 0; i < 10; ++i) sm_[i] += smA_ * (target_.p[i] - sm_[i]);
        lvl_ = dbToGain(target_.levelDb);
        if (want_ != cur_)
        {
            prev_ = cur_; cur_ = want_; fade_ = 0.0f;
            dirty_[prev_] = true;
            algos_[(size_t)cur_]->clear();          // buffers a background pass has not reached yet are cleared here
            dirty_[cur_] = false;
            for (int i = 0; i < 10; ++i) sm_[i] = target_.p[i];   // new algorithm: its knobs jump to where they are
        }
        for (int tries = 0; tries < kNumAlgos; ++tries)       // empty one idle algorithm a slice at a time
        {
            sweep_ = (sweep_ + 1) % kNumAlgos;
            if (sweep_ == cur_ || sweep_ == prev_ || !dirty_[sweep_]) continue;
            if (algos_[(size_t)sweep_]->cleanSome()) dirty_[sweep_] = false;
            break;
        }
        Knobs k;
        for (int i = 0; i < 10; ++i) k.p[i] = sm_[i];
        k.freeze = target_.freeze;
        algos_[(size_t)cur_]->control(k, n);
        if (prev_ >= 0) { Knobs z = k; z.freeze = false; algos_[(size_t)prev_]->control(z, n); }
    }

    std::unique_ptr<Algo> algos_[kNumAlgos];
    Settings target_;
    float sm_[10] = {};
    int cur_ = 0, prev_ = -1, want_ = 0;
    float fade_ = 1.0f, fadeStep_ = 0.001f, fs_ = 48000.0f, smA_ = 0.05f, actA_ = 0.01f, actG_ = 1.0f, lvl_ = 1.0f;
    float dcL_ = 0.0f, dcR_ = 0.0f, dcA_ = 0.0001f;
    bool first_ = true;
    bool dirty_[kNumAlgos] = {};
    int sweep_ = 0;
};

}   // namespace sp
