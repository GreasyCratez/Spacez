// render_demos.cpp - renders every program on a plucked chord to WAV files for listening on this PC.
//   build/render_demos.exe <output folder>
// SPDX-License-Identifier: MIT
#include "sp_engine.h"
#include "sp_params.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace sp;

static void writeWav(const std::string& path, const std::vector<float>& l, const std::vector<float>& r, int fs)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    const uint32_t n = (uint32_t)l.size(), bytes = n * 4;
    auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); w32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    w32(16); w16(1); w16(2); w32((uint32_t)fs); w32((uint32_t)fs * 4); w16(4); w16(16);
    std::fwrite("data", 1, 4, f); w32(bytes);
    for (uint32_t i = 0; i < n; ++i)
    {
        const int16_t a = (int16_t)std::lround(std::fmax(-1.0f, std::fmin(1.0f, l[i])) * 32767.0f);
        const int16_t b = (int16_t)std::lround(std::fmax(-1.0f, std::fmin(1.0f, r[i])) * 32767.0f);
        std::fwrite(&a, 2, 1, f); std::fwrite(&b, 2, 1, f);
    }
    std::fclose(f);
}

// plucked strings (Karplus-Strong), a chord struck at 0, a second hit at 3.2 s, then silence
static std::vector<float> chord(int frames, int fs)
{
    std::vector<float> out((size_t)frames, 0.0f);
    uint32_t rs = 777u;
    for (int hit = 0; hit < 2; ++hit)
        for (float hz : hit == 0 ? std::vector<float>{ 82.4f, 123.5f, 164.8f, 196.0f, 246.9f, 329.6f } : std::vector<float>{ 110.0f, 164.8f, 220.0f, 277.2f, 329.6f })
        {
            const int len = (int)((float)fs / hz);
            std::vector<float> ring((size_t)len);
            for (auto& v : ring) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; v = (float)(rs >> 8) * (2.0f / 16777216.0f) - 1.0f; }
            int p = 0;
            const int start = hit == 0 ? 0 : (int)(3.2f * (float)fs);
            for (int i = start; i < frames && i < start + 2 * fs; ++i)
            {
                out[(size_t)i] += 0.12f * ring[(size_t)p];
                const float nx = 0.5f * (ring[(size_t)p] + ring[(size_t)((p + 1) % len)]) * 0.996f;
                ring[(size_t)p] = nx; p = (p + 1) % len;
            }
        }
    return out;
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : ".";
    const int fs = 48000, frames = 9 * fs;
    const std::vector<float> in = chord(frames, fs);
    Engine e;
    e.prepare((float)fs);
    int n = 0;
    for (const spp::Program& pr : spp::kPrograms)
    {
        Settings s;
        s.algo = pr.algo;
        for (int i = 0; i < 10; ++i) s.p[i] = pr.k[i] * 0.01f;
        e.set(s);
        e.reset();
        std::vector<float> l((size_t)frames), r((size_t)frames);
        for (int pos = 0; pos < frames; pos += 128)
        {
            const int m = std::min(128, frames - pos);
            e.process(in.data() + pos, in.data() + pos, l.data() + pos, r.data() + pos, m);
        }
        char name[160];
        std::snprintf(name, sizeof name, "%s/%02d %s.wav", dir.c_str(), ++n, pr.name);
        writeWav(name, l, r, fs);
        std::printf("wrote %s\n", name);
    }
    return 0;
}
