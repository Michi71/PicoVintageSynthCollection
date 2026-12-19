# Adafruit Fruit Jam

The Adafruit Fruit Jam is an RP2350B
board (48 GPIOs, 16 MB flash, 8 MB PSRAM) with an onboard TI TLV320DAC3100
codec driving a 3.5 mm headphone jack and a small Class-D speaker. The
`fruit_jam` board variant builds every instrument for it; the sound comes out
of the board itself, no audio HAT needed.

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
| status LED | GP25 | GP29 |
| stdio over UART | on (uart0) | off, see below |

Everything else -- clocking, flash timing, the instruments themselves -- is
the same as on a Pico 2.

**stdio over UART is off.** The Fruit Jam's board header makes uart1 the
default UART, and DIN MIDI owns uart1 and its interrupt exclusively
(`core/src/midi_serial.cpp`). Leaving stdio on would make the SDK claim the
same UART at start-up.

**DIN MIDI is on GP8/GP9, not GP4/GP5.** On the Fruit Jam GP4 and GP5 are
BUTTON2 and BUTTON3. The MIDI TX pad is driven at 12 mA, and pressing BUTTON2
would short it to ground; BUTTON3 would feed the receiver garbage. GP8/GP9 are
the board's labelled UART1 pins on the header. There is no MIDI jack on the
board: a DIN MIDI interface (opto-coupler in, 2 x 33 R out, as in
`hardware/`) wired to D8/D9 and 3V3 works as on the reference board. USB MIDI
works without any of that.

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
- powers the headphone drivers (0 dB) and the Class-D speaker (-6 dB analogue
  volume, +6 dB driver gain, left channel only: the speaker is mono).

### Headphones switch the speaker off

The codec has a headset detector on the jack. It is enabled at start-up with
a 128 ms debounce in the codec itself. The main loop calls
`audio_output_poll()`, which on this board reads the detector (page 0,
register 0x43, bits 6:5) at most every 250 ms. While anything is plugged in
the Class-D amplifier is powered down (page 1, register 0x20, bit 7); when the
plug comes out it is powered up again. The headphone outputs are never
switched: they simply carry the signal whether something is listening or not.

The cost is one single-byte I2C read every 250 ms, about 0.1 ms on I2C0,
which nothing else in the firmware uses. The codec is only written when the
state changes. A read that fails leaves the speaker as it was.

**Not yet confirmed on hardware:** that the Fruit Jam's jack is wired to the
codec's detector so that it reports a plain headphone plug. If plugging in
does not silence the speaker, the first thing to check is the status the
codec reports (`tlv320dac3100_headset_status()`: 0 nothing, 1 headphones,
3 headset with microphone); some designs need MICBIAS (page 1, register 0x2E)
powered for the detector to see a plug.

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
