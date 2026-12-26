// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71

// Host stand-in: the clock is a variable the test sets.
#pragma once
#include <cstdint>
extern uint32_t g_hostTimeUs;
inline uint32_t time_us_32() { return g_hostTimeUs; }
