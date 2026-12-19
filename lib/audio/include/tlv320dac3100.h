// SPDX-License-Identifier: GPL-3.0-or-later
//
// Minimal I2C driver for the TI TLV320DAC3100 onboard the Adafruit Fruit Jam.
// Configures the DAC for 32-bit stereo I2S slave operation using BCLK as the
// PLL input (no external MCLK required) and enables the headphone outputs
// (HPL/HPR). The mono Class-D speaker stays powered down for now.

#ifndef _PICOFACE_TLV320DAC3100_H
#define _PICOFACE_TLV320DAC3100_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Hardware-reset and initialize the TLV320DAC3100 over I2C0 for 32-bit stereo
// I2S at sample_freq Hz. Call after PIO I2S is enabled so BCLK is already
// toggling when the internal PLL powers up.
bool tlv320dac3100_init(uint32_t sample_freq);

// Re-tune the PLL / NDAC dividers if sample_freq moves into a different clock
// tier (e.g. 32 kHz <-> 44.1/48 kHz). No-op when the tier is unchanged because
// BCLK = 64 * fs tracks fs automatically within the 80..110 MHz PLL window.
bool tlv320dac3100_set_sample_rate(uint32_t sample_freq);

#ifdef __cplusplus
}
#endif

#endif // _PICOFACE_TLV320DAC3100_H
