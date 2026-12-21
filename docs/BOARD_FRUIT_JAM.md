# Adafruit Fruit Jam

The Adafruit Fruit Jam is an RP2350B
board (48 GPIOs, 16 MB flash, 8 MB PSRAM) with an onboard TI TLV320DAC3100
codec driving a 3.5 mm headphone jack and a small Class-D speaker. The
`fruit_jam` board variant builds every instrument for it; the sound comes out
of the board's headphone jack, no audio HAT needed. The speaker is off for
now, see below.

```bash
cmake -S . -B build-fruit-jam -G Ninja -DCMAKE_BUILD_TYPE=Release -DPICOFACE_BOARD=fruit_jam
cmake --build build-fruit-jam
```

or, with the presets in `CMakePresets.json`:

```bash
cmake --preset fruit-jam
cmake --build --preset fruit-jam
```

The images land in `build-fruit-jam/<instrument>.uf2`. Hold BUTTON1 (BOOT)
while plugging in USB, then copy the `.uf2` onto the `RP2350` drive.

## What the variant changes

| | default (`pico`) | `fruit_jam` |
|---|---|---|
| SDK board | `sparkfun_promicro_rp2350` | `adafruit_fruit_jam` (RP2350B, 16 MB) |
| I2S DIN / BCLK / WS | GP26 / GP27 / GP28 | GP24 / GP26 / GP27 |
| DAC | external I2S DAC, no control bus | TLV320DAC3100, set up over I2C0 (GP20/21, 0x18) |
| DIN MIDI TX / RX (uart1) | GP4 / GP5 | GP8 / GP9 (header D8 / D9) |
| encoder switches SEL / A / B | GP8 / GP14 / GP15 | GP0 / GP4 / GP5 (BUTTON1 / 2 / 3) |
| DIN MIDI RX pull | none (4k7 on the board) | internal pull-up |
| status LED | GP25 | GP29 |
| stdio over UART | on (uart0) | off, see below |

Everything else -- clocking, flash timing, the instruments themselves -- is
the same as on a Pico 2. The pins and the pull hang on one define,
`PICOFACE_BOARD_FRUIT_JAM`, which `cmake/PicoFaceInstrument.cmake` passes for
this variant only; the default build does not see any of it.

**stdio over UART is off.** The Fruit Jam's board header makes uart1 the
default UART, and DIN MIDI owns uart1 and its interrupt exclusively
(`core/src/midi_serial.cpp`). Leaving stdio on would make the SDK claim the
same UART at start-up, and every `printf` would go out of the MIDI port. So
`cmake/PicoFaceInstrument.cmake` neither enables nor links `pico_stdio_uart`
for this board; `picotool info` on a Fruit Jam image lists no UART pins.

**DIN MIDI is on GP8/GP9, not GP4/GP5.** On the Fruit Jam GP4 and GP5 are
BUTTON2 and BUTTON3. The MIDI TX pad is driven at 12 mA, and pressing BUTTON2
would short it to ground; BUTTON3 would feed the receiver garbage. GP8/GP9 are
the board's labelled UART1 pins on the header. There is no MIDI jack on the
board: a DIN MIDI interface (opto-coupler in, 2 x 33 R out, as in
`hardware/`) wired to D8/D9 and 3V3 should work as on the reference board, but
has not been tested yet. USB MIDI works without any of that. With nothing
wired, the RX pin's internal pull-up keeps the input idle; without it the pin
would float and noise could be read as MIDI.

## The codec

`lib/audio/src/tlv320dac3100.c` is a small register-level driver, built only
for this variant (`PICOFACE_DAC_TLV320`). `init_audio()` starts the PIO I2S
first, so that BCLK is already running, then:

- pulses the shared peripheral reset (GP22, also the ESP32-C6's) and
  soft-resets the codec;
- runs the codec PLL from BCLK (64 x fs), so the MCLK pin (GP25) is unused.
  The PLL has to stay between 80 and 110 MHz, which takes three divider sets:
  44.1/48 kHz, 32 kHz and 22.05/24 kHz. `audio_set_sample_freq()` changes the
  set when an instrument switches its rate across one of those borders, with
  the DAC muted while the PLL relocks;
- sets I2S, 32-bit words, codec as clock slave;
- powers the headphone drivers (0 dB) and leaves the Class-D speaker
  unrouted, muted and powered down.

### The speaker is off

Sound comes only from the headphone jack, which works as a line output too.
The speaker itself works: with its amplifier forced on, a test build played
through the speaker and the jack at once.

What did not work is switching it automatically. The codec has a headset
detector (page 0, register 0x43), and the first version of this variant
powered the speaker down whenever the detector reported a plug. On a Fruit Jam
the speaker then stayed silent with the jack empty as well, so the detector does
not report the jack the way that code assumed -- whether the jack's detect
contact reaches the codec, or MICBIAS (page 1, register 0x2E) has to be on for
it to see anything, is not known. Until it is, the speaker stays off rather
than playing on top of the headphones.

### Measured on hardware

Recorded from the headphone jack into a PC line input:

- PicoFaceCM (32 kHz): A3 and A4 at 220.9 and 441.8 Hz, +7 cents -- the
  rounding of the integer I2S clock divider at 444 MHz, exactly as expected.
  Clocks and the 32 kHz divider set are right.
- PicoFaceCP (44.1 kHz): plays cleanly, but 6.5 % flat (A4 at 410 Hz) on
  every note. **Open.** CP is in tune on the reference board. What is known:
  - The engine is in tune: rendered on the host (`tools/host_tests/cp`), A3, A4
    and A5 of the default voice are within 9 cents. The board plays the same
    three notes lower by one constant ratio, 0.934.
  - The codec's 44.1 kHz divider set is not a likely cause. It works out to
    exactly BCLK / 64, one codec sample per I2S frame, and the recordings show
    a clean tone without the sidebands that slipped samples or gaps would leave.
  - The I2S divider rounds down, so it can only make the pitch sharp: 78 at
    444 MHz gives 44 471 Hz, +14 cents.
  - CP's stored settings on that board had tuning and transpose at default.
  - One suspect is a stray pitch bend. When this was measured, DIN MIDI RX
    (GP9) floated, and a bend received there stays in force and is not saved.
    RX now has a pull-up; the measurement has not been repeated since.

## The panel

Not supported on this board yet. The default panel's pins are taken on the
Fruit Jam: GP2 (OLED SDA) is the USB-host D-, GP3 is the ESP32-C6's ACK line,
GP11 (an encoder pin) switches the USB-host 5 V supply, and GP12-15 go to the
HDMI connector. The instruments run without a display; the onboard buttons are
already mapped to the three encoder switches.

The plan for a Fruit Jam panel, not implemented:

- the OLED on the STEMMA QT port (I2C0, GP20/21), next to the codec at 0x18;
  the OLED answers at 0x3C. The bus would have to run at the codec's 400 kHz,
  not the reference board's 1 MHz;
- the three encoders on A0-A5 (GP40-45), which needs PIO1 re-based to
  GPIO 16-47 before the encoder programs are loaded;
- the switches stay on BUTTON1-3.

## Unused here

HDMI, the ESP32-C6, the USB host ports, the SD card, the PSRAM and the
NeoPixels (GP32) are not touched by any instrument.
