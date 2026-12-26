// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71

// Host stand-in: the LED goes nowhere.
#pragma once
#include <cstdint>
inline void gpio_put(unsigned, bool) {}
