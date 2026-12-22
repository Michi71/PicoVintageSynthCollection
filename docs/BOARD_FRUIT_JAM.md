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
| DIN MIDI TX / RX (uart1) | GP4 / GP5 | GP10 / GP41 (header D10 / A1) |
| DIN MIDI RX pull | none (4k7 on the board) | internal pull-up |
| OLED (SH1106) | I2C1, GP2 / GP3, 1 MHz | I2C0, GP20 / GP21 (STEMMA QT), 400 kHz |
| encoders SEL / A / B (A, B pins) | GP7,6 / GP11,10 / GP13,12, all on PIO1 | GP6,7 / GP42,43 / GP44,45 (D6,D7 / A2,A3 / A4,A5); SEL on PIO0, A and B on PIO1 at GPIO base 16 |
| encoder switches SEL / A / B | GP8 / GP14 / GP15 | GP0 / GP4 / GP5 (BUTTON1 / 2 / 3) |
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

**DIN MIDI is on D10/A1, not GP4/GP5 or D8/D9.** On the Fruit Jam GP4 and
GP5 are BUTTON2 and BUTTON3; the MIDI TX pad is driven at 12 mA, and pressing
BUTTON2 would short it to ground. D8/D9 carry the board's UART1 label, but the
schematic wires them to the ESP32-C6's UART0 (its TXD0 reaches GP9 through
R28, GP8 drives its RXD0). The ESP32 is reset with the codec on GP22, and its
boot log then arrives on MIDI RX: on CP that was a random pitch bend at every
start, see the measurements below. So MIDI uses UART1 on GP10 (D10, TX through
the RP2350's alternate UART function) and GP41 (A1, RX -- the silkscreen
labels A1 "TX1", the RP2350's function table says RX).

There is no MIDI jack on the board: a DIN MIDI interface (opto-coupler in,
2 x 33 R out, as in `hardware/`) wired to D10, A1, GND and 3V3 should work as on
the reference board, but has not been tested yet. USB MIDI works without any
of that. With nothing wired, the RX pin's internal pull-up keeps the input idle.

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
- PicoFaceCP (44.1 kHz): first measured 6.5 % flat on every note, then, after
  a reflash, 7 % sharp. Both were a **pitch bend** left in force: after a
  centred bend (E0 00 40) A3, A4 and A5 measure +14, +2 and +12 cents, the
  same I2S divider offset as CM, and stay there. The engine, the clocks and the
  44.1 kHz divider set are right.

  The bend came from the ESP32-C6. Its UART0 TX is wired to GP9, where DIN
  MIDI RX was then, and the codec set-up resets it (GP22) at every start;
  its boot log, read as MIDI at 31250 baud, decoded as a pitch bend with a
  different value each boot (about -133, +105 and +47 cents were measured). A
  5.1 kOhm pull-up on D9 did not stop it, as the ESP32 drives the line. DIN
  MIDI has moved off GP8/GP9 since (see above).

## The panel

The reference panel's pins are taken on the Fruit Jam (GP2 is the USB-host
D-, GP3 the ESP32-C6's busy line, GP11 the USB-host 5 V enable, GP12-15
HDMI), so the variant has its own map, in `core/include/project_config.h`:

- **OLED** on the STEMMA QT socket (I2C0, GP20/21), the same bus as the codec
  (0x18; the SH1106 is 0x3C), at the codec's 400 kHz. A full screen then takes
  about 60 ms to push instead of 24; the push is still paced in half tile rows
  between audio blocks.
- **Encoders** on the header's odd row, all next to each other: SEL on D6/D7
  (header pins 15, 13), A on A2/A3 (23, 21), B on A4/A5 (19, 17). A PIO reaches
  GPIO 0-31 or 16-47, not both, so SEL runs on PIO0 beside the I2S program and
  A/B on PIO1 re-based to GPIO 16-47. If one counts the wrong way, swap its
  two wires.
- **Switches** stay on BUTTON1-3.

The header has exactly eight free signal pins -- D6, D7, D10, A1-A5. D8/D9 go
to the ESP32-C6 (above), MOSI/MISO/SCK (GP31/28/30) are shared with it, and
PERIPH_RST is the codec's reset; A0 (GP40) is not on the header. Two of the
eight are MIDI and six the encoders, which is why the OLED is on the STEMMA
QT socket rather than the header.

The panel has not been tested on a Fruit Jam yet.

## Unused here

HDMI, the ESP32-C6, the USB host ports, the SD card, the PSRAM and the
NeoPixels (GP32) are not touched by any instrument. The ESP32-C6 is only reset,
as a side effect of the codec's reset.
