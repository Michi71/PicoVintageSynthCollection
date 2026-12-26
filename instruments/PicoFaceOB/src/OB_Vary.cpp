// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71

// OB_Vary.cpp - see OB_Vary.h.
//
// Part of PicoFaceOB, GPL-3.0-or-later (see instruments/PicoFaceOB/LICENSE).

#include "OB_Vary.h"

#include <cstring>

#include "ob_presets.h"

namespace {

// xorshift32. The state must never be 0.
uint32_t next(uint32_t& rng)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

float unit(uint32_t& rng) { return (float)(next(rng) >> 8) * (1.f / 16777216.f); } // 0 .. <1

// 0 .. n-1. In integers: unit() * n in float can round up to n.
int below(uint32_t& rng, int n) { return (int)(((uint64_t)next(rng) * (uint32_t)n) >> 32); }

// -1 .. 1, triangular: most moves are small, a few use the whole range.
float spread(uint32_t& rng) { return unit(rng) - unit(rng); }

float clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

// The oscillators' coarse pitch is 0..48 semitones (OB_Engine::applyParam).
constexpr int kSemis = 48;

int toSemis(float v) { return (int)(v * (float)kSemis + 0.5f); }

// Back into range by octaves, so an interval stays the interval it was.
float fromSemis(int s)
{
    while (s < 0) s += 12;
    while (s > kSemis) s -= 12;
    return (float)s / (float)kSemis;
}

// The position at which a parameter does nothing.
float neutral(uint8_t id) { return id == OB_ENV_TO_PITCH ? 0.5f : 0.f; }

} // namespace

uint32_t& obVaryStir(uint32_t& rng, uint32_t entropy)
{
    rng ^= entropy * 2654435761u;
    if (rng == 0) rng = 0x0B0B0B0Bu;
    next(rng);
    return rng;
}

void obVary(const float* in, float* out, float depth, uint32_t& rng)
{
    static const int8_t kIntervals[] = {-12, -7, -5, 5, 7, 12};
    depth = clamp01(depth);

    for (uint8_t i = 0; i < OB_PARAM_COUNT; ++i)
    {
        const ObParamDesc& d = obParams[i];
        const float amount = (float)d.amount * 0.01f * depth;
        float v = in[i];

        switch (d.vary)
        {
        case OBV_FIXED:
            break;
        case OBV_SLIDE:
            v += amount * spread(rng);
            break;
        case OBV_SCALE:
            v = neutral(i) + (v - neutral(i)) * (1.f + amount * spread(rng));
            break;
        case OBV_PICK:
            if (unit(rng) < amount)
            {
                // One of the other positions, never the one it is on.
                const int cur = (int)(v * (float)(d.steps - 1) + 0.5f);
                const int pos = (cur + 1 + below(rng, d.steps - 1)) % d.steps;
                v = (float)pos / (float)(d.steps - 1);
            }
            break;
        case OBV_INTERVAL:
            if (unit(rng) < amount)
            {
                v = fromSemis(toSemis(v) + kIntervals[below(rng, (int)sizeof(kIntervals))]);
            }
            break;
        }
        out[i] = clamp01(v);
    }
}

void obReroll(const float* in, float* out, uint32_t& rng)
{
    // Whole sections, because the values inside one belong together: a cutoff
    // of 0 is a dead filter on its own and a bass with its envelope amount.
    const float* osc = obPresets[below(rng, OB_NPRESETS)].value;
    const float* flt = obPresets[below(rng, OB_NPRESETS)].value;
    const float* amp = obPresets[below(rng, OB_NPRESETS)].value;
    const float* lfo = obPresets[below(rng, OB_NPRESETS)].value;

    memcpy(out, in, sizeof(float) * OB_PARAM_COUNT);

    for (int i = OB_OSC1_MIX; i <= OB_BRIGHTNESS; ++i) out[i] = osc[i];
    for (int i = OB_CUTOFF; i <= OB_FILT_RELEASE; ++i) out[i] = flt[i];
    // The envelope's pitch and pulse width amounts go with the oscillators:
    // they are the sweep of a sync sound and a wrong note on any other.
    for (int i = OB_ENV_TO_PITCH; i <= OB_ENV_PW_BOTH; ++i) out[i] = osc[i];
    for (int i = OB_AMP_ATTACK; i <= OB_AMP_RELEASE; ++i) out[i] = amp[i];
    for (int i = OB_LFO_RATE; i <= OB_LFO_TO_VOL; ++i) out[i] = lfo[i];
    out[OB_PORTAMENTO] = amp[OB_PORTAMENTO];
    out[OB_VOICE_SLOP] = osc[OB_VOICE_SLOP];

    // A factory patch's volume makes up for how loud its oscillators and
    // filter are, so of the two donors' volumes the lower one is the safe one:
    // over 1200 rerolls with two notes held, 7 % clip instead of 17 % (the
    // factory bank itself: 11 %).
    out[OB_VOLUME] = osc[OB_VOLUME] < flt[OB_VOLUME] ? osc[OB_VOLUME] : flt[OB_VOLUME];

    // Keep the register, take the interval.
    out[OB_OSC1_PITCH] = in[OB_OSC1_PITCH];
    out[OB_OSC2_PITCH] = fromSemis(toSemis(in[OB_OSC1_PITCH]) + toSemis(osc[OB_OSC2_PITCH]) -
                                   toSemis(osc[OB_OSC1_PITCH]));
}
