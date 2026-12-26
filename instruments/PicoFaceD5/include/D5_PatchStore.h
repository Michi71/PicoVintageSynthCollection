// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71

// D5_PatchStore.h -- the patches received over MIDI, and their flash mirror.
//
// Sixty-four slots in RAM, the size of a D-50's internal memory, addressed by
// absolute patch index so they can shadow patches of any bank. A write only
// changes RAM and marks the slot's flash sector; the caller picks a moment of
// silence and calls storeStep() until nothing is dirty. That keeps a stream
// of DT1 messages from costing one erase each.

#ifndef D5_PATCHSTORE_H
#define D5_PATCHSTORE_H

#include <cstdint>

class D5_PatchStore {
public:
    static constexpr int kPatchBytes = 448;
    static constexpr int kSlots = 64;
    static constexpr int kSlotsPerSector = 8;
    static constexpr int kSectors = kSlots / kSlotsPerSector;

    // Reads the flash mirror. A sector that fails its check comes up empty
    // and costs its eight patches, not the other fifty-six.
    void load();

    // The received patch for this absolute index, or null.
    const uint8_t* find(int index) const;

    // Writes part of a patch. A patch not held yet is seeded from `builtIn`,
    // so a message with a few bytes leaves the rest intact; with all slots
    // taken, the patch that has been held longest makes room.
    void write(int index, int off, const uint8_t* data, int len, const uint8_t* builtIn);

    bool remove(int index);         // false if nothing was held for it
    void clear();
    int  used() const;

    // Changes with every write, so a caller with a clock can tell how long
    // ago the last one was.
    uint32_t revision() const { return revision_; }

    bool dirty() const { return dirty_ != 0; }
    // Three failed attempts in a row; cleared by the next write.
    bool failed() const { return failures_ >= kMaxFailures; }
    // Brings one dirty sector to flash. Erasing stops the CPU for some 50 ms.
    // Returns true if it touched the flash; a sector whose content is there
    // already is only ticked off.
    bool storeStep();

private:
    static constexpr int kMaxFailures = 3;

    int  slotOf(int index) const;
    void touch(int slot);
    void buildSector(int sector) const;

    uint8_t  data_[kSlots][kPatchBytes] = {};
    // Absolute patch index plus one, so that the zero these start as means
    // free. The D-50's own voice free list uses the same trick.
    uint16_t owner_[kSlots] = {};
    // Order of arrival, for replacing the oldest. Stored too: which patch is
    // the oldest must not change with a power cycle.
    uint32_t stamp_[kSlots] = {};
    uint32_t lastStamp_ = 0;
    uint32_t revision_ = 0;
    uint32_t dirty_ = 0;            // one bit per sector
    int      failures_ = 0;
};

#endif // D5_PATCHSTORE_H
