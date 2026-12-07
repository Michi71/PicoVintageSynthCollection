// nuked_hl_harness.inc -- offline JV-880 renders on Nuked-SC55.
//
// build_nuked_hl.sh splices this into a generated COPY of Nuked-SC55's
// src/mcu.cpp, ahead of main(). It replaces the SDL audio/MIDI/LCD start-up
// and MCU_Run() with hl_prepare() (before MCU_Init, so the NVRAM image and the
// patch are in place for the reset) and hl_run() (a plain loop over the body
// of Nuked's work_thread, with no waiting). Nothing of Nuked-SC55 is in this
// repository; see README.md, "The reverb, measured on Nuked-SC55".
//
// Everything is passed in the environment, so Nuked's own argument parsing
// (-jv880) is left alone:
//   HL_NVRAM  NVRAM image to start from (jv880_nvram.bin)
//   HL_ROM2   jv880_rom2.bin, to copy the patch from
//   HL_BANK   0 internal, 1 A, 2 B         HL_PATCH  0..63
//   HL_SET    "tone:off:val,..."  tone -1 addresses the patch bytes directly,
//             as jv_engine_test's --set does
//   HL_NOTE HL_VEL   HL_HOLD HL_TAIL HL_BOOT (seconds)   HL_OUT  wav path
//
// The patch goes in the way the reference plugin does it: its 362 bytes into
// the temporary patch at nvram[0x0d70], nvram[0x11] = 1, then the reset.
// The firmware needs MORE than 3 s to boot -- at 3 s the note is silent, at
// 6 s it plays -- so HL_BOOT defaults to 8. Output is the chip's 64 kHz.
#include <vector>
#include <cstdlib>

static double hl_env(const char* k, double d) {
    const char* v = getenv(k);
    return v ? atof(v) : d;
}

static bool hl_prepare(int, char**) {
    if (const char* nv = getenv("HL_NVRAM")) {
        FILE* f = fopen(nv, "rb");
        if (!f) { fprintf(stderr, "cannot open %s\n", nv); return false; }
        const size_t n = fread(nvram, 1, NVRAM_SIZE, f);
        fclose(f);
        if (n == 0) { fprintf(stderr, "empty %s\n", nv); return false; }
    }
    if (const char* r2 = getenv("HL_ROM2")) {
        static const long kBankOff[3] = {0x008CE0, 0x010CE0, 0x018CE0};
        const int bank = (int)hl_env("HL_BANK", 1), idx = (int)hl_env("HL_PATCH", 0);
        if (bank < 0 || bank > 2 || idx < 0 || idx > 63) { fprintf(stderr, "bad patch\n"); return false; }
        std::vector<uint8_t> rom(0x40000);
        FILE* f = fopen(r2, "rb");
        if (!f) { fprintf(stderr, "cannot open %s\n", r2); return false; }
        const size_t n = fread(rom.data(), 1, rom.size(), f);
        fclose(f);
        if (n != rom.size()) { fprintf(stderr, "short %s\n", r2); return false; }
        uint8_t p[362];
        memcpy(p, rom.data() + kBankOff[bank] + (long)idx * 362, 362);
        if (const char* s = getenv("HL_SET")) {
            const std::string all(s);
            size_t pos = 0;
            while (pos < all.size()) {
                const size_t c = all.find(',', pos);
                const std::string item = all.substr(pos, c == std::string::npos ? std::string::npos : c - pos);
                int t, o, v;
                if (sscanf(item.c_str(), "%d:%d:%d", &t, &o, &v) == 3) {
                    const int at = t >= 0 ? 26 + t * 84 + o : o;
                    if (at >= 0 && at < 362) p[at] = (uint8_t)v;
                }
                if (c == std::string::npos) break;
                pos = c + 1;
            }
        }
        memcpy(&nvram[0x0d70], p, 362);
        nvram[0x11] = 1;
    }
    return true;
}

static void hl_step() {
    if (pcm.config_reg_3c & 0x40) sample_write_ptr &= ~3;
    else                          sample_write_ptr &= ~1;
    if (!mcu.ex_ignore) MCU_Interrupt_Handle(); else mcu.ex_ignore = 0;
    if (!mcu.sleep) MCU_ReadInstruction();
    mcu.cycles += 12;   // Nuked's own assumption, kept
    PCM_Update(mcu.cycles);
    TIMER_Clock(mcu.cycles);
    MCU_UpdateUART_RX();
    MCU_UpdateUART_TX();
    MCU_UpdateAnalog(mcu.cycles);
}

static const int kHlRate = 64000;

static void hl_run_until(long frames) {
    while (sample_write_ptr < frames * 2) hl_step();
}

static int hl_run(int, char**) {
    const double boot = hl_env("HL_BOOT", 8.0), hold = hl_env("HL_HOLD", 0.5),
                 tail = hl_env("HL_TAIL", 5.0);
    const int note = (int)hl_env("HL_NOTE", 60), vel = (int)hl_env("HL_VEL", 100);
    const long total = (long)((boot + hold + tail + 0.1) * kHlRate);
    // One buffer for the whole run, so MCU_PostSample never wraps.
    audio_buffer_size = (int)(total * 2 + 4096);
    sample_buffer = (short*)calloc((size_t)audio_buffer_size, sizeof(short));
    sample_write_ptr = 0;

    const long t0 = (long)(boot * kHlRate);
    hl_run_until(t0);
    MCU_PostUART(0x90); MCU_PostUART((uint8_t)note); MCU_PostUART((uint8_t)vel);
    hl_run_until(t0 + (long)(hold * kHlRate));
    MCU_PostUART(0x80); MCU_PostUART((uint8_t)note); MCU_PostUART(0);
    const long t1 = t0 + (long)((hold + tail) * kHlRate);
    hl_run_until(t1);

    const char* out = getenv("HL_OUT") ? getenv("HL_OUT") : "hl.wav";
    FILE* f = fopen(out, "wb");
    if (!f) { fprintf(stderr, "cannot write %s\n", out); return 1; }
    const uint32_t frames = (uint32_t)(t1 - t0), bytes = frames * 4;
    auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
    fwrite("RIFF", 1, 4, f); u32(36 + bytes); fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(kHlRate); u32(kHlRate * 4); u16(4); u16(16);
    fwrite("data", 1, 4, f); u32(bytes);
    fwrite(sample_buffer + t0 * 2, 2, (size_t)frames * 2, f);
    fclose(f);
    return 0;
}
