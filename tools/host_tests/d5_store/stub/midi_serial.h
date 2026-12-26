// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71

// Host stand-in: the DIN side sends the same bytes as USB, so they are dropped.
#pragma once
#include <cstdint>
struct MidiSerialStub { void write(const uint8_t*, uint16_t) {} };
inline MidiSerialStub& midiSerial() { static MidiSerialStub s; return s; }
