// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71

// D5_PatchStore.cpp -- received patches in RAM and their flash mirror.
//
// Every 4 KB sector stands alone: a 64-byte header with its own CRC, then
// eight patches. Power lost during a write costs that sector at most.
//
// The write path is the one from veeprom.cpp, m1_memory.cpp and vs_store.cpp,
// for the same reason: after an erase or program the SDK leaves the QMI
// timing at a value that is not stable at the raised clock, so the write runs
// from SRAM and restores the timing before the next fetch from flash.

#include "D5_PatchStore.h"

#include <cstring>

#include "veeprom.h"   // veeprom_crc32, VEEPROM_NUM_SECTORS

namespace {

constexpr uint32_t kMagic   = 0x31503544u;   // "D5P1"
constexpr uint32_t kVersion = 1u;
constexpr uint32_t kSector  = 4096u;

struct Header {
    uint32_t magic;
    uint32_t crc;                                    // over all that follows
    uint32_t version;
    uint32_t stamp[D5_PatchStore::kSlotsPerSector];
    uint16_t owner[D5_PatchStore::kSlotsPerSector];
    uint32_t reserved;
};
static_assert(sizeof(Header) == 64, "header");

constexpr uint32_t kCrcFrom  = 8u;                   // behind magic and crc
constexpr uint32_t kUsedBytes =
    sizeof(Header) + D5_PatchStore::kSlotsPerSector * D5_PatchStore::kPatchBytes;
static_assert(kUsedBytes <= kSector, "eight patches and a header fit a sector");

// One sector at a time is assembled here.
alignas(4) uint8_t g_sector[kSector];

}  // namespace

#if defined(D5_STORE_HOST_TEST)

uint8_t d5_store_sim_flash[D5_PatchStore::kSectors * kSector];
int     d5_store_sim_writes = 0;
bool    d5_store_sim_broken = false;

static const uint8_t* flashImage() { return d5_store_sim_flash; }
static void writeSector(const uint8_t* buf, uint32_t s) {
    ++d5_store_sim_writes;
    if (!d5_store_sim_broken) memcpy(d5_store_sim_flash + s * kSector, buf, kSector);
}

#elif defined(PICO_ON_DEVICE) && PICO_ON_DEVICE

#include "hardware/flash.h"
#include "hardware/sync.h"
#include "pico/platform.h"
#include "pico_hw.h"
#include "project_config.h"

// Below the veeprom's two sectors, PicoFaceJ6's one, PicoFaceM1's eight and
// PicoFaceVS's ten: flash outside the image survives a switch of instrument,
// so this must not write into another instrument's store. Moving it orphans
// what is stored.
#define D5_STORE_FLASH_OFFSET \
    (PICO_FLASH_SIZE_BYTES - \
     (VEEPROM_NUM_SECTORS + 1u + 8u + 10u + (uint32_t)D5_PatchStore::kSectors) * kSector)

static const uint8_t* flashImage() {
    return (const uint8_t*)(XIP_BASE + D5_STORE_FLASH_OFFSET);
}

static void __no_inline_not_in_flash_func(writeSector)(const uint8_t* buf, uint32_t s) {
    const uint32_t ints = save_and_disable_interrupts();
    flash_range_erase(D5_STORE_FLASH_OFFSET + s * kSector, kSector);
    flash_range_program(D5_STORE_FLASH_OFFSET + s * kSector, buf, kSector);
#if PICO_RP2350
    picoface_flash_after_write();
    __dsb();
    __isb();
#endif
    restore_interrupts(ints);
}

#else
#error "D5_PatchStore.cpp: host builds need D5_STORE_HOST_TEST"
#endif

void D5_PatchStore::load() {
    memset(owner_, 0, sizeof owner_);
    memset(stamp_, 0, sizeof stamp_);
    lastStamp_ = 0;
    dirty_ = 0;
    failures_ = 0;
    for (int s = 0; s < kSectors; ++s) {
        const uint8_t* f = flashImage() + (uint32_t)s * kSector;
        Header h;
        memcpy(&h, f, sizeof h);
        if (h.magic != kMagic || h.version != kVersion ||
            veeprom_crc32(f + kCrcFrom, kUsedBytes - kCrcFrom) != h.crc)
            continue;
        for (int i = 0; i < kSlotsPerSector; ++i) {
            if (h.owner[i] == 0) continue;
            const int slot = s * kSlotsPerSector + i;
            // The same patch twice: it moved to another slot, and the power
            // went before the sector it left was rewritten. The later one
            // counts.
            const int twin = slotOf(h.owner[i] - 1);
            if (twin >= 0) {
                if (stamp_[twin] >= h.stamp[i]) { touch(slot); continue; }
                owner_[twin] = 0;
                touch(twin);
            }
            owner_[slot] = h.owner[i];
            stamp_[slot] = h.stamp[i];
            memcpy(data_[slot], f + sizeof(Header) + i * kPatchBytes, kPatchBytes);
            if (h.stamp[i] > lastStamp_) lastStamp_ = h.stamp[i];
        }
    }
}

int D5_PatchStore::slotOf(int index) const {
    const uint16_t want = (uint16_t)(index + 1);
    if (index < 0) return -1;
    for (int k = 0; k < kSlots; ++k)
        if (owner_[k] == want) return k;
    return -1;
}

const uint8_t* D5_PatchStore::find(int index) const {
    const int k = slotOf(index);
    return k >= 0 ? data_[k] : nullptr;
}

void D5_PatchStore::touch(int slot) {
    dirty_ |= 1u << (slot / kSlotsPerSector);
    failures_ = 0;
    ++revision_;
}

void D5_PatchStore::write(int index, int off, const uint8_t* data, int len,
                          const uint8_t* builtIn) {
    if (index < 0 || off < 0 || len <= 0 || off + len > kPatchBytes) return;
    int k = slotOf(index);
    if (k < 0) {
        // A free slot, or else the one with the lowest stamp.
        k = 0;
        for (int i = 0; i < kSlots; ++i) {
            if (owner_[i] == 0) { k = i; break; }
            if (stamp_[i] < stamp_[k]) k = i;
        }
        memcpy(data_[k], builtIn, kPatchBytes);
        owner_[k] = (uint16_t)(index + 1);
        stamp_[k] = ++lastStamp_;
    }
    for (int b = 0; b < len; ++b) data_[k][off + b] = data[b] & 0x7F;
    touch(k);
}

bool D5_PatchStore::remove(int index) {
    const int k = slotOf(index);
    if (k < 0) return false;
    owner_[k] = 0;
    touch(k);
    return true;
}

void D5_PatchStore::clear() {
    for (int k = 0; k < kSlots; ++k) {
        if (owner_[k] == 0) continue;
        owner_[k] = 0;
        touch(k);
    }
}

int D5_PatchStore::used() const {
    int n = 0;
    for (int k = 0; k < kSlots; ++k) n += owner_[k] != 0;
    return n;
}

// A sector without patches is an erased one, so an emptied store leaves
// nothing behind.
void D5_PatchStore::buildSector(int sector) const {
    memset(g_sector, 0xFF, sizeof g_sector);
    Header h{};
    bool any = false;
    for (int i = 0; i < kSlotsPerSector; ++i) {
        const int slot = sector * kSlotsPerSector + i;
        if (owner_[slot] == 0) continue;
        any = true;
        h.owner[i] = owner_[slot];
        h.stamp[i] = stamp_[slot];
        memcpy(g_sector + sizeof h + i * kPatchBytes, data_[slot], kPatchBytes);
    }
    if (!any) return;
    h.magic = kMagic;
    h.version = kVersion;
    memcpy(g_sector, &h, sizeof h);
    h.crc = veeprom_crc32(g_sector + kCrcFrom, kUsedBytes - kCrcFrom);
    memcpy(g_sector, &h, sizeof h);
}

bool D5_PatchStore::storeStep() {
    if (!dirty_ || failed()) return false;
    int s = 0;
    while (!(dirty_ & (1u << s))) ++s;
    buildSector(s);
    const uint8_t* f = flashImage() + (uint32_t)s * kSector;
    const bool same = memcmp(f, g_sector, kSector) == 0;
    if (!same) writeSector(g_sector, (uint32_t)s);
    if (same || memcmp(f, g_sector, kSector) == 0) {
        dirty_ &= ~(1u << s);
        failures_ = 0;
    } else {
        ++failures_;
    }
    return !same;
}
