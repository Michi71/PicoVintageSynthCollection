// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71

// ob_params.h - the parameter set PicoFaceOB exposes on its three encoders
// and over MIDI CC.
//
// Every value is normalised 0..1, which is exactly what the OB-Xf parameter
// setters expect; the engine does the linsc/logsc mapping to native units.
// The table is the single source of truth for the panel, the CC map and the
// persisted settings record - the same arrangement as sm_cc_map.h.
//
// Settings version 4 reordered the enum into panel sections and added nine
// parameters for the factory preset import. All of them drive fields that the
// ported Voice code always computed anyway (env->pitch/PW, PW offset, noise
// colour, LFO->volume, Xpander modes) - exposing them costs nothing per
// sample and lets ~200 more OB-Xf factory patches translate.
//
// Part of PicoFaceOB, GPL-3.0-or-later (see instruments/PicoFaceOB/LICENSE).
#ifndef OB_PARAMS_H
#define OB_PARAMS_H

#include <stdint.h>

enum ObParam : uint8_t {
    // oscillators and mixer
    OB_OSC1_MIX = 0,
    OB_OSC2_MIX,
    OB_OSC2_DETUNE,
    OB_OSC1_SAW,
    OB_OSC1_PULSE,
    OB_OSC2_SAW,
    OB_OSC2_PULSE,
    OB_PULSE_WIDTH,
    OB_PW_OFFSET,        // osc2-only pulse width offset
    OB_OSC_SYNC,
    OB_CROSSMOD,
    OB_NOISE_MIX,
    OB_NOISE_COLOR,      // white / pink / red
    OB_RINGMOD_MIX,
    OB_OSC1_PITCH,
    OB_OSC2_PITCH,
    OB_BRIGHTNESS,
    // filter
    OB_CUTOFF,
    OB_RESONANCE,
    OB_FOUR_POLE,
    OB_FILTER_ENV_AMT,   // bipolar: 0.5 neutral, below = inverted envelope
    OB_FILTER_KEYTRACK,
    OB_MULTIMODE,
    OB_PUSH_2POLE,
    OB_BP_BLEND,         // 2 pole: multimode blends LP-BP-HP instead of LP-HP
    OB_XPANDER,          // 4 pole Xpander mode enable
    OB_XPANDER_MODE,     // 15 pole-mix responses
    // filter envelope and its modulation targets
    OB_FILT_ATTACK,
    OB_FILT_DECAY,
    OB_FILT_SUSTAIN,
    OB_FILT_RELEASE,
    OB_ENV_TO_PITCH,     // bipolar: 0.5 neutral, +-40 semitones
    OB_ENV_PITCH_BOTH,   // off = osc2 only (sync sweep territory)
    OB_ENV_TO_PW,        // bipolar: 0.5 neutral
    OB_ENV_PW_BOTH,      // off = osc2 only
    // amp envelope
    OB_AMP_ATTACK,
    OB_AMP_DECAY,
    OB_AMP_SUSTAIN,
    OB_AMP_RELEASE,
    // LFO 1 (global)
    OB_LFO_RATE,
    OB_LFO_WAVE,
    OB_LFO_TO_PITCH,
    OB_LFO_TO_PW,
    OB_LFO_TO_CUTOFF,
    OB_LFO_TO_VOL,       // tremolo depth
    // global
    OB_PORTAMENTO,
    OB_VOICE_SLOP,
    OB_VOLUME,
    OB_BEND_RANGE,       // performance switch, applyPreset() leaves it alone
    OB_PARAM_COUNT
};

// How "Vary sound" may move a parameter (OB_Vary.cpp). It is a column of the
// table below rather than a list of its own, so that a new parameter stays one
// edit. A row that leaves it out is OBV_FIXED.
enum ObVaryKind : uint8_t {
    OBV_FIXED = 0,  // never moves
    OBV_SLIDE,      // moves by up to +-amount % of the travel
    OBV_SCALE,      // its distance from neutral grows or shrinks by up to
                    // amount %, so what is off stays off: for everything that
                    // turns a note into an effect once it is no longer zero
    OBV_PICK,       // switch or selector: amount % chance of a new position
    OBV_INTERVAL    // amount % chance of a step by a fourth, fifth or octave
};

struct ObParamDesc {
    const char* name;   // <= 10 chars, the 128 px display is not wide
    float       def;    // power-on default, 0..1
    uint8_t     cc;     // MIDI CC for send and receive, 0xFF = none
    uint8_t     steps;  // 0 = continuous, otherwise the number of discrete positions
    ObVaryKind  vary;   // what a variation does with it
    uint8_t     amount; // percent at full depth, see ObVaryKind
};

// CC assignment follows the house rules from ARCHITECTURE.md section 6a:
// standard controllers where they genuinely fit (71 resonance, 72 release,
// 73 attack, 74 cutoff), the GM effect block for modulation, the rest out of
// the undefined ranges (85-90, 102-119 and 20-31 for the preset-import
// parameters). CC 31 is "Vary sound" (OB_Ui::randomCc). CC 7, 64 and 120/121/123 stay free.
inline const ObParamDesc obParams[OB_PARAM_COUNT] = {
    {"Osc1 Mix",  0.80f, 102, 0, OBV_SLIDE,    30},
    {"Osc2 Mix",  0.00f, 103, 0, OBV_SLIDE,    40},
    {"Detune",    0.10f, 104, 0, OBV_SLIDE,    30},
    {"Osc1 Saw",  1.00f, 105, 2, OBV_PICK,     30},
    {"Osc1 Puls", 0.00f, 106, 2, OBV_PICK,     30},
    {"Osc2 Saw",  1.00f, 107, 2, OBV_PICK,     30},
    {"Osc2 Puls", 0.00f, 108, 2, OBV_PICK,     30},
    {"PulseWid",  0.50f,  70, 0, OBV_SLIDE,    50},
    {"PW Ofs2",   0.00f,  24, 0, OBV_SLIDE,    30},
    {"Sync",      0.00f, 109, 2, OBV_PICK,     15},
    {"Crossmod",  0.00f, 110, 0, OBV_SCALE,    70},
    {"Noise",     0.00f, 111, 0, OBV_SCALE,    70},
    {"NoiseCol",  0.00f,  25, 3, OBV_PICK,     30},
    {"RingMod",   0.00f, 112, 0, OBV_SCALE,    70},
    {"Osc1 Semi", 0.50f,  84, 0, OBV_FIXED,     0},
    {"Osc2 Semi", 0.50f, 113, 0, OBV_INTERVAL, 35},
    {"Bright",    1.00f,  75, 0, OBV_SLIDE,    30},

    {"Cutoff",    1.00f,  74, 0, OBV_SLIDE,    30},
    {"Resonance", 0.00f,  71, 0, OBV_SLIDE,    40},
    // 2 pole at power-on: the OB-X voice card has only the discrete 2 pole
    // state variable filter; the 4 pole mode is the OB-Xa/OB-8 side of OB-Xf.
    {"4 Pole",    0.00f, 114, 2, OBV_PICK,     25},
    {"Env Amt",   0.50f, 115, 0, OBV_SLIDE,    20},
    {"Keytrack",  0.00f, 116, 0, OBV_SLIDE,    50},
    {"Multimode", 0.00f, 117, 0, OBV_SLIDE,    30},
    {"Push",      0.00f, 118, 2, OBV_PICK,     25},
    {"BP Blend",  0.00f,  29, 2, OBV_PICK,     15},
    {"Xpander",   0.00f,  27, 2, OBV_PICK,     10},
    {"XpandMode", 0.00f,  28, 15, OBV_PICK,     30},

    {"F Attack",  0.00f,  76, 0, OBV_SLIDE,    25},
    {"F Decay",   0.30f,  77, 0, OBV_SLIDE,    30},
    {"F Sustain", 0.00f,  78, 0, OBV_SLIDE,    40},
    {"F Release", 0.20f,  79, 0, OBV_SLIDE,    25},
    {"Env Pitch", 0.50f,  20, 0, OBV_SCALE,    50},
    {"EnvP Both", 1.00f,  21, 2, OBV_FIXED,     0},
    {"Env PW",    0.50f,  22, 0, OBV_SLIDE,    20},
    {"EnvPW Both",1.00f,  23, 2, OBV_PICK,     25},

    {"A Attack",  0.00f,  73, 0, OBV_SLIDE,    20},
    {"A Decay",   0.30f,  80, 0, OBV_SLIDE,    30},
    {"A Sustain", 1.00f,  81, 0, OBV_SLIDE,    40},
    {"A Release", 0.20f,  72, 0, OBV_SLIDE,    25},

    // 0.38 on the upstream logsc(0, 250, 3775) curve is ~1.5 Hz, the same
    // power-on rate the previous 0.30 gave on the old 0.01..50 Hz curve.
    {"LFO Rate",  0.38f,  92, 0, OBV_SLIDE,    25},
    {"LFO Wave",  0.00f,  93, 5, OBV_PICK,     35},
    {"LFO Pitch", 0.00f,  94, 0, OBV_SCALE,    60},
    {"LFO PW",    0.00f,  95, 0, OBV_SLIDE,    40},
    {"LFO Cutof", 0.00f, 119, 0, OBV_SLIDE,    35},
    {"LFO Vol",   0.00f,  26, 0, OBV_SCALE,    70},

    {"Portamnto", 0.00f,   5, 0, OBV_SCALE,    50},
    {"Slop",      0.20f,  86, 0, OBV_SLIDE,    20},
    {"Volume",    0.80f,  87, 0, OBV_FIXED,     0},

    // The bend assembly's Narrow/Broad switch: 2 or 12 semitones, the two
    // calibration points in the OB-X service manual (0.167 V / 1.000 V).
    // Like the hardware switch it is a performance control - applyPreset()
    // leaves it alone.
    {"BendRange", 0.00f,  85, 2, OBV_FIXED,     0},
};

#endif // OB_PARAMS_H
