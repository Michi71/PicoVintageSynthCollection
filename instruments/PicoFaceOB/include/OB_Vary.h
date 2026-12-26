// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71

// OB_Vary.h - parameter randomisation (issue #12): pure functions from one
// parameter set to another. Undo and applying the result are OB_Engine's job.
//
// Part of PicoFaceOB, GPL-3.0-or-later (see instruments/PicoFaceOB/LICENSE).

#ifndef OB_VARY_H
#define OB_VARY_H

#include <cstdint>

#include "ob_params.h"

// Mixes fresh entropy (a microsecond timer at the moment of a button press)
// into the generator state and returns it.
uint32_t& obVaryStir(uint32_t& rng, uint32_t entropy);

// A bounded mutation of 'in', following the vary/amount columns of obParams.
// depth 0..1 scales every amount; 0 returns the sound unchanged.
void obVary(const float* in, float* out, float depth, uint32_t& rng);

// A new sound: oscillators, filter, amp envelope and LFO each taken whole from
// a factory patch of their own. 'in' supplies what stays: the register
// oscillator 1 plays in and the bend range.
void obReroll(const float* in, float* out, uint32_t& rng);

#endif // OB_VARY_H
