// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71

// Host stand-in: collects what the instrument sends.
#pragma once
#include <cstdint>
#include <vector>
struct MidiOutStub {
    std::vector<uint8_t> bytes;
    bool write(const uint8_t* d, uint16_t n) { bytes.insert(bytes.end(), d, d + n); return true; }
};
MidiOutStub& usbMidiOut();
