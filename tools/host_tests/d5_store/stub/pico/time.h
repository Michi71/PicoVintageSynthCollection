// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71

// Host stand-in: the engine only times its own blocks, and no time passes.
#pragma once
#include <cstdint>
typedef uint64_t absolute_time_t;
inline absolute_time_t get_absolute_time() { return 0; }
inline int64_t absolute_time_diff_us(absolute_time_t a, absolute_time_t b) { return (int64_t)(b - a); }
