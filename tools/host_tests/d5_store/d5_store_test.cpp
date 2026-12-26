// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71

// d5_store_test.cpp -- PicoFaceD5's memory for received patches.
//
// The real instrument, driven the way the core drives it: SysEx in, audio
// blocks and UI ticks, and a "power cycle" that builds a new instrument on
// the same simulated flash. The bank and the sample are invented
// (make_stand_ins.py); nothing here comes from a D-50.
//
//   ../ui/build_ui_kit.sh    (once, builds the u8g2 archive)
//   ./build_d5_store.sh && ./d5_store_test out

#include "ui_shot.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "../src/D5_Instrument.cpp"   // the class itself is local to that file
#include "d5_patch_data.h"             // the stand-in bank
#include "midi_output_usb.h"

extern "C" {
extern const int16_t d5_pcm_blob[128] = {};
extern const int16_t d5_pcm_blob_end[1] = {};
}
volatile uint32_t g_i2s_underrun_count = 0;
MidiOutStub& usbMidiOut() { static MidiOutStub s; return s; }

extern uint8_t d5_store_sim_flash[];
extern int     d5_store_sim_writes;
extern bool    d5_store_sim_broken;

namespace {

constexpr int kPatch = 448;
constexpr int kSector = 4096;
constexpr int kFlash = 8 * kSector;
constexpr uint32_t kInternal = 0x8000;      // 02-00-00

int g_failed = 0;
void check(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) ++g_failed;
}

using Bytes = std::vector<uint8_t>;

// A recognisable patch. The last block carries the name in the panel's
// alphabet: "A" plus a letter that follows the tag.
Bytes patch(int tag) {
    Bytes p(kPatch);
    for (int i = 0; i < kPatch; ++i) p[i] = (uint8_t)((tag * 5 + i * 3) % 7);
    for (int i = 0; i < 18; ++i) p[6 * 64 + i] = 0;
    p[6 * 64] = 1;
    p[6 * 64 + 1] = (uint8_t)(1 + tag % 26);
    return p;
}

struct Rig {
    std::unique_ptr<D5Instrument> inst;
    uint32_t now = 1000;

    Rig() { powerCycle(); }
    void powerCycle() {
        inst = std::make_unique<D5Instrument>();
        inst->init();
    }

    // The core's loop: ten 2 ms blocks, one UI tick.
    void tick(picoface::ui::InputState in = {}) {
        int32_t buf[128];
        for (int i = 0; i < 10; ++i) inst->render(buf, 64);
        now += 20;
        in.nowMs = now;
        inst->uiTick(uishot::display(), in);
    }
    void run(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 20) tick(); }

    void turn(picoface::ui::Encoder e, int steps) {
        picoface::ui::InputState in{};
        in.encoderDelta[(int)e] = (int8_t)steps;
        tick(in);
    }
    void hold(picoface::ui::Button b, bool allThree = false) {
        picoface::ui::InputState in{};
        for (int i = 0; i < 3; ++i) in.buttonDown[i] = allThree || i == (int)b;
        in.buttonLongPress[(int)b] = true;
        tick(in);
    }
    void selectPatch(int index) {
        inst->controlChange(0, 0, (uint8_t)(index / 64));
        inst->programChange(0, (uint8_t)(index % 64));
    }

    void send(uint8_t cmd, uint32_t addr, const uint8_t* d, int n) {
        Bytes m = {0xF0, 0x41, 0x00, 0x14, cmd, (uint8_t)(addr >> 14 & 0x7F),
                   (uint8_t)(addr >> 7 & 0x7F), (uint8_t)(addr & 0x7F)};
        m.insert(m.end(), d, d + n);
        int sum = 0;
        for (size_t i = 5; i < m.size(); ++i) sum += m[i];
        m.push_back((uint8_t)((128 - sum % 128) % 128));
        m.push_back(0xF7);
        inst->sysEx(m.data(), m.size());
    }
    // As a bulk dump arrives: 256 data bytes a message, across patch borders.
    void dump(int slot, const Bytes& data) {
        for (size_t at = 0; at < data.size(); at += 256)
            send(0x12, kInternal + (uint32_t)(slot * kPatch + at), &data[at],
                 (int)std::min<size_t>(256, data.size() - at));
    }
    // RQ1 for one patch of the bank the panel is on.
    Bytes request(int slot) {
        const uint32_t addr = kInternal + (uint32_t)(slot * kPatch);
        const uint8_t size[3] = {0, kPatch >> 7, kPatch & 0x7F};
        usbMidiOut().bytes.clear();
        send(0x11, addr, size, 3);
        Bytes out;
        const Bytes& b = usbMidiOut().bytes;
        for (size_t i = 0; i < b.size();) {
            size_t end = i;
            while (b[end] != 0xF7) ++end;
            out.insert(out.end(), b.begin() + i + 8, b.begin() + end - 1);
            i = end + 1;
        }
        return out;
    }
};

Bytes builtIn(int index) {
    return Bytes(d5::kPatchData[index], d5::kPatchData[index] + kPatch);
}

}  // namespace

int main(int argc, char** argv) {
    using picoface::ui::Button;
    using picoface::ui::Encoder;
    const char* shots = argc > 1 ? argv[1] : nullptr;
    memset(d5_store_sim_flash, 0xFF, kFlash);

    Rig r;
    check(r.request(5) == builtIn(5), "blank flash: the built-in patch answers");

    // --- one patch, and when it is written
    r.dump(5, patch(5));
    check(r.request(5) == patch(5), "a received patch is there at once");
    r.run(1000);
    check(d5_store_sim_writes == 0, "nothing written within a second");
    r.run(1000);
    check(d5_store_sim_writes == 1, "written after a quiet moment, one sector");
    r.powerCycle();
    check(r.request(5) == patch(5), "it survives the power cycle");
    check(r.request(6) == builtIn(6), "its neighbour is still the built-in one");

    // --- sending the same again costs no erase
    r.dump(5, patch(5));
    r.run(3000);
    check(d5_store_sim_writes == 1, "the same patch again writes nothing");

    // --- a held key postpones the write
    const uint8_t one = 1;
    r.inst->noteOn(0, 60, 100);
    r.send(0x12, kInternal + 5 * kPatch + 10, &one, 1);
    r.run(4000);
    check(d5_store_sim_writes == 1, "no write while a key is held");
    r.inst->noteOff(0, 60, 0);
    r.run(8000);
    check(d5_store_sim_writes == 2, "written after the key is let go");
    Bytes edited = patch(5);
    edited[10] = 1;
    r.powerCycle();
    check(r.request(5) == edited, "a single changed byte is kept, the rest intact");

    // --- the temporary area stays temporary
    r.send(0x12, 0, &one, 1);
    r.run(3000);
    check(d5_store_sim_writes == 2, "an edit in the temporary area writes nothing");

    // --- a whole bank, sent to bank 2 while a patch of bank 1 is held
    r.selectPatch(64);
    Bytes bank;
    for (int i = 0; i < 64; ++i) { const Bytes p = patch(i + 1); bank.insert(bank.end(), p.begin(), p.end()); }
    r.dump(0, bank);
    const int before = d5_store_sim_writes;
    r.tick();
    r.run(2500);
    check(d5_store_sim_writes == before + 8, "a bank of 64 takes eight sectors");
    r.powerCycle();
    r.selectPatch(64);
    bool all = true;
    for (int i = 0; i < 64; ++i) all = all && r.request(i) == patch(i + 1);
    check(all, "all 64 survive the power cycle");
    r.selectPatch(0);
    check(r.request(5) == builtIn(5), "the oldest patch made room for the 65th");

    // --- "oldest" outlives the power cycle: slot 0 now holds the youngest
    r.dump(0, patch(9));
    check(r.request(0) == patch(9), "one more patch finds a place");
    r.selectPatch(64);
    check(r.request(0) == builtIn(64) && r.request(63) == patch(64),
          "it replaced the oldest, not the first slot");

    // --- the panel
    r.run(3000);
    r.powerCycle();
    r.selectPatch(65);
    r.turn(Encoder::Sel, 9);
    r.run(600);
    if (shots) uishot::save(shots, "d5_memory_saved");
    r.hold(Button::ParamA);
    check(r.request(1) == builtIn(65), "holding PARAM A resets the current patch");
    r.run(100);
    if (shots) uishot::save(shots, "d5_memory_unsaved");
    r.run(3000);
    r.hold(Button::ParamB);
    r.run(100);
    if (shots) uishot::save(shots, "d5_memory_sure");
    check(r.request(2) == patch(3), "holding PARAM B asks first");
    r.run(6000);
    r.hold(Button::ParamB);
    check(r.request(2) == patch(3), "the question lapses after five seconds");
    r.hold(Button::ParamB, true);
    check(r.request(2) == patch(3), "all three buttons are not an answer");
    r.hold(Button::ParamB);
    check(r.request(2) == builtIn(66), "holding it again resets all");
    r.run(3000);
    if (shots) uishot::save(shots, "d5_memory_empty");
    bool blank = true;
    for (int i = 0; i < kFlash; ++i) blank = blank && d5_store_sim_flash[i] == 0xFF;
    check(blank, "an emptied memory leaves erased flash");
    r.powerCycle();
    r.selectPatch(64);
    check(r.request(2) == builtIn(66), "and stays empty after the power cycle");

    // --- damage stays in its sector
    r.dump(0, bank);
    r.run(3000);
    d5_store_sim_flash[2 * kSector + 1000] ^= 0x10;
    r.powerCycle();
    r.selectPatch(64);
    int good = 0, lost = 0;
    for (int i = 0; i < 64; ++i) {
        good += r.request(i) == patch(i + 1);
        lost += r.request(i) == builtIn(64 + i);
    }
    check(good == 56 && lost == 8, "a damaged sector costs its eight patches only");

    // --- power lost between two sectors: the patch is there twice
    memset(d5_store_sim_flash, 0xFF, kFlash);
    {
        auto st = std::make_unique<D5_PatchStore>();
        st->load();
        const Bytes seed = builtIn(0);
        for (int i = 0; i < 9; ++i) st->write(i, 0, patch(i).data(), kPatch, seed.data());
        while (st->dirty()) st->storeStep();
        const Bytes old(d5_store_sim_flash, d5_store_sim_flash + kSector);
        st->remove(8);
        st->remove(0);
        st->write(100, 0, patch(1).data(), kPatch, seed.data());   // takes slot 0
        st->write(0, 0, patch(20).data(), kPatch, seed.data());    // patch 0 moves to slot 8
        while (st->dirty()) st->storeStep();
        memcpy(d5_store_sim_flash, old.data(), kSector);           // sector 0 never got there
        st->load();
        const uint8_t* p = st->find(0);
        check(p && memcmp(p, patch(20).data(), kPatch) == 0, "of two copies the later one counts");
        while (st->dirty()) st->storeStep();
        st->load();
        check(!st->dirty() && st->used() == 8, "and the stale copy is cleaned up");
    }

    // --- a flash that does not take the write
    d5_store_sim_broken = true;
    r.powerCycle();
    r.selectPatch(0);
    r.dump(3, patch(12));
    int writes = d5_store_sim_writes;
    r.run(5000);
    check(d5_store_sim_writes == writes + 3, "a failing flash gets three attempts, not more");
    r.turn(Encoder::Sel, 9);
    r.run(600);
    if (shots) uishot::save(shots, "d5_memory_failed");
    check(r.request(3) == patch(12), "the patch still plays from RAM");
    d5_store_sim_broken = false;

    std::printf(g_failed ? "%d FAILED\n" : "all passed\n", g_failed);
    return g_failed ? 1 : 0;
}
