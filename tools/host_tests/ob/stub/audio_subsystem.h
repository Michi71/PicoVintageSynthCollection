// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71

// Host stand-in: the block size of the firmware (lib/audio).
#pragma once
#include "audio_i2s.h"
#define SAMPLES_PER_BUFFER 64  // MUST match DMA_BUFFER_LEN (LFO block timing)
