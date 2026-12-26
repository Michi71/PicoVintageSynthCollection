// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71

// ob_ui_test.cpp - PicoFaceOB's Randomize screen, driven through the real
// instrument: encoders and MIDI in, the settings record out. The record is
// what the core writes to flash, so comparing it is comparing the sound.
//
//   ../ui/build_ui_kit.sh    (once, builds the u8g2 archive)
//   ./build_ob_ui.sh && ./ob_ui_test out && ../ui/to_png.sh out

#include "ui_shot.h"

#include "picoface/instrument.h"

#include "ob_params.h"

#include <array>
#include <cstdio>
#include <cstring>

uint32_t g_hostTimeUs = 12345;
volatile uint32_t g_i2s_underrun_count = 0;

namespace {

using picoface::ui::InputState;
using Sound = std::array<float, OB_PARAM_COUNT>;

int g_failures = 0;
uint32_t g_ms = 0;

void check(bool ok, const char* what)
{
    std::printf("[%s] %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) g_failures++;
}

picoface::Instrument& inst() { return picoface::instrument(); }

void tick(InputState in = {})
{
    g_ms += 40;
    g_hostTimeUs += 40321;
    in.nowMs = g_ms;
    inst().uiTick(uishot::display(), in);
    int32_t block[2 * 64];
    inst().render(block, 64); // drains the ring
}

void turn(int encoder, int steps)
{
    for (int i = 0; i < (steps < 0 ? -steps : steps); ++i) {
        InputState in{};
        in.encoderDelta[encoder] = steps < 0 ? -1 : 1;
        tick(in);
    }
}

void press()
{
    InputState in{};
    in.buttonPressed[0] = true;
    tick(in);
    tick();
}

void openMenu()
{
    InputState in{};
    in.buttonLongPress[0] = true;
    tick(in);
}

Sound sound()
{
    Sound s;
    inst().settingsSave((uint8_t*)s.data(), sizeof(s));
    return s;
}

void shot(const char* dir, const char* name) { tick(); uishot::save(dir, name); }

} // namespace

int main(int argc, char** argv)
{
    const char* dir = argc > 1 ? argv[1] : ".";
    inst().init();
    inst().uiInit(uishot::display());
    inst().programChange(0, 5);
    const Sound start = sound();

    check(inst().settingsVersion() == 4 && inst().settingsSize() == sizeof(Sound),
          "the settings record is unchanged, a stored sound survives the update");

    // CC 31 with the switch off, as after every power-on.
    inst().controlChange(0, 31, 127);
    inst().controlChange(0, 31, 0);
    tick();
    check(sound() == start, "CC 31 does nothing while the switch is off");

    openMenu();
    shot(dir, "ob_menu");
    turn(0, 1);
    press(); // Randomize, cursor on "Vary sound"
    shot(dir, "ob_randomize");

    press();
    const Sound v1 = sound();
    check(v1 != start, "Vary sound changes the sound");
    press();
    const Sound v2 = sound();
    check(v2 != v1, "pressing again varies further");
    shot(dir, "ob_randomize_undo2");

    for (int i = 0; i < 200; ++i) tick(); // 8 s, the menus time out after 5
    turn(0, 1);
    press();
    check(sound() == v1, "the screen stays open, Undo steps back once");
    press();
    check(sound() == start, "Undo again is back at the start, bit for bit");
    press();
    check(sound() == start, "Undo with nothing left does nothing");

    turn(1, 40); // PARAM A: depth to its upper stop
    turn(0, 1);
    shot(dir, "ob_randomize_depth");
    check(sound() == start, "turning PARAM A edits the depth, not a parameter");

    turn(0, 1);
    press(); // Full random
    check(sound() != start, "Full random changes the sound");
    turn(0, -2);
    press();
    check(sound() == start, "and Undo takes it back");

    turn(0, 3);
    press(); // MIDI CC31 On
    shot(dir, "ob_randomize_cc");
    inst().controlChange(0, 31, 127);
    tick();
    const Sound c1 = sound();
    check(c1 != start, "CC 31 varies once the switch is on");
    for (uint8_t v = 126; v >= 64; --v) inst().controlChange(0, 31, v);
    tick();
    check(sound() == c1, "a sweep inside the upper half does not fire again");
    inst().controlChange(0, 31, 0);
    inst().controlChange(0, 31, 127);
    tick();
    check(sound() != c1, "the next press does");

    turn(0, 1);
    press(); // << BACK to the menu
    turn(0, 3);
    press(); // << BACK to the panel
    shot(dir, "ob_panel");
    const Sound before = sound();
    turn(1, 3);
    turn(1, -3);
    turn(2, 1);
    check(sound() != before, "back on the panel the encoders edit parameters");

    inst().programChange(0, 5);
    openMenu();
    turn(0, 1);
    press();
    turn(0, 1);
    press();
    check(sound()[OB_CUTOFF] == start[OB_CUTOFF], "loading a preset clears the undo steps");

    std::printf(g_failures ? "\n%d test(s) FAILED\n" : "\nall passed\n", g_failures);
    return g_failures ? 1 : 0;
}
