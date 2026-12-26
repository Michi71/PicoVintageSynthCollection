// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71

// Host stand-in: the underrun counter, which the test sets.
#pragma once
#include <cstdint>
extern volatile uint32_t g_i2s_underrun_count;
