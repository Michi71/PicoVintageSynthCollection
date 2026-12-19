// SPDX-License-Identifier: GPL-3.0-or-later
//
// Minimal TI TLV320DAC3100 I2C driver for Adafruit Fruit Jam.
//
// Fruit Jam wiring (boards/adafruit_fruit_jam.h):
//   I2C0:        SDA = GP20, SCL = GP21, 7-bit address = 0x18
//   PERIPH_RST:  GP22 (active-low shared reset with ESP32-C6)
//   I2S:         DIN = GP24, BCLK = GP26, WS = GP27 (32-bit stereo, BCLK = 64*fs)
//
// Clocking:
//   PLL_CLKIN = BCLK (64 * fs), CODEC_CLKIN = PLL_CLK, P = 1, D = 0, DOSR = 128.
//   The TLV320DAC3100 PLL VCO must stay in [80 MHz, 110 MHz]:
//     tier 0 (fs > 36 kHz, e.g. 44.1 / 48 kHz): R=1, J=32, NDAC=4, MDAC=4
//       44.1 kHz -> PLL = 90.3168 MHz, DAC_CLK = 22.5792 MHz, MOD = 5.6448 MHz
//       48.0 kHz -> PLL = 98.3040 MHz, DAC_CLK = 24.5760 MHz, MOD = 6.1440 MHz
//     tier 1 (24 kHz < fs <= 36 kHz, e.g. 32 kHz): R=1, J=48, NDAC=6, MDAC=4
//       32.0 kHz -> PLL = 98.3040 MHz, DAC_CLK = 16.3840 MHz, MOD = 4.0960 MHz
//     tier 2 (fs <= 24 kHz, e.g. 22.05 / 24 kHz): R=2, J=32, NDAC=8, MDAC=4
//       22.05 kHz -> PLL = 90.3168 MHz, DAC_CLK = 11.2896 MHz, MOD = 2.8224 MHz
//
// Outputs: headphones only, for now. The Class-D speaker amplifier is left
// powered down and its driver muted. An automatic switch on the codec's
// headset detector was tried and taken out again: on the Fruit Jam the
// detector did not report the jack reliably (docs/BOARD_FRUIT_JAM.md).

#include "tlv320dac3100.h"

#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/i2c.h"

#define TLV320_I2C_ADDR         0x18u
#define TLV320_I2C_BAUD_HZ      (400u * 1000u)
#define TLV320_I2C_TIMEOUT_US   10000u

#ifdef PICO_DEFAULT_I2C_INSTANCE
#define TLV320_I2C_INST         PICO_DEFAULT_I2C_INSTANCE()
#else
#define TLV320_I2C_INST         i2c0
#endif

#ifdef PICO_DEFAULT_I2C_SDA_PIN
#define TLV320_SDA_PIN          PICO_DEFAULT_I2C_SDA_PIN
#else
#define TLV320_SDA_PIN          20u
#endif

#ifdef PICO_DEFAULT_I2C_SCL_PIN
#define TLV320_SCL_PIN          PICO_DEFAULT_I2C_SCL_PIN
#else
#define TLV320_SCL_PIN          21u
#endif

#ifdef ADAFRUIT_FRUIT_JAM_PERIPH_RESET_PIN
#define TLV320_RESET_PIN        ADAFRUIT_FRUIT_JAM_PERIPH_RESET_PIN
#else
#define TLV320_RESET_PIN        22u
#endif

static int8_t   s_clock_tier = -1;
static bool     s_initialized = false;
static int8_t   s_page = -1;            // last page selected, -1 = unknown

static bool tlv320_write_reg(uint8_t reg, uint8_t val)
{
    const uint8_t buf[2] = { reg, val };
    return i2c_write_timeout_us(TLV320_I2C_INST, TLV320_I2C_ADDR, buf, 2, false, TLV320_I2C_TIMEOUT_US) == 2;
}

static bool tlv320_select_page(uint8_t page)
{
    if (s_page == (int8_t)page) return true;
    const bool ok = tlv320_write_reg(0x00u, page);
    s_page = ok ? (int8_t)page : -1;
    return ok;
}


static int8_t tlv320_tier_for_rate(uint32_t sample_freq)
{
    if (sample_freq > 36000u) {
        return 0;   // 44.1 / 48 kHz
    }
    if (sample_freq > 24000u) {
        return 1;   // 32 kHz
    }
    return 2;       // 22.05 / 24 kHz
}

static bool tlv320_apply_clocks(int8_t tier)
{
    uint8_t pll_r, pll_j, ndac;
    const uint8_t pll_p = 1u;
    const uint8_t mdac  = 4u;
    const uint16_t dosr = 128u;

    switch (tier) {
    case 0:
        pll_r = 1u; pll_j = 32u; ndac = 4u;
        break;
    case 1:
        pll_r = 1u; pll_j = 48u; ndac = 6u;
        break;
    default:
        pll_r = 2u; pll_j = 32u; ndac = 8u;
        break;
    }

    if (!tlv320_select_page(0x00u)) return false;

    // Power down NDAC/MDAC and PLL before changing multipliers
    if (!tlv320_write_reg(0x0Bu, ndac)) return false;
    if (!tlv320_write_reg(0x0Cu, mdac)) return false;
    if (!tlv320_write_reg(0x05u, (uint8_t)((pll_p << 4) | pll_r))) return false;

    // Page 0 Reg 4: PLL_CLKIN = BCLK (D3:D2 = 01), CODEC_CLKIN = PLL_CLK (D1:D0 = 11)
    if (!tlv320_write_reg(0x04u, 0x07u)) return false;

    // PLL J, D = 0
    if (!tlv320_write_reg(0x06u, pll_j)) return false;
    if (!tlv320_write_reg(0x07u, 0x00u)) return false;
    if (!tlv320_write_reg(0x08u, 0x00u)) return false;

    // Power up PLL with P and R
    if (!tlv320_write_reg(0x05u, (uint8_t)(0x80u | (pll_p << 4) | pll_r))) return false;
    sleep_ms(15);

    // Power up NDAC, MDAC, and program DOSR = 128
    if (!tlv320_write_reg(0x0Bu, (uint8_t)(0x80u | ndac))) return false;
    if (!tlv320_write_reg(0x0Cu, (uint8_t)(0x80u | mdac))) return false;
    if (!tlv320_write_reg(0x0Du, (uint8_t)((dosr >> 8) & 0x03u))) return false;
    if (!tlv320_write_reg(0x0Eu, (uint8_t)(dosr & 0xFFu))) return false;

    s_clock_tier = tier;
    return true;
}

bool tlv320dac3100_init(uint32_t sample_freq)
{
    // Hardware reset (active low, shared peripheral reset on Fruit Jam GP22)
    gpio_init(TLV320_RESET_PIN);
    gpio_set_dir(TLV320_RESET_PIN, GPIO_OUT);
    gpio_put(TLV320_RESET_PIN, 0);
    sleep_ms(10);
    gpio_put(TLV320_RESET_PIN, 1);
    sleep_ms(10);

    // Bring up I2C0 on GP20/GP21
    i2c_init(TLV320_I2C_INST, TLV320_I2C_BAUD_HZ);
    gpio_set_function(TLV320_SDA_PIN, GPIO_FUNC_I2C);
    gpio_set_function(TLV320_SCL_PIN, GPIO_FUNC_I2C);
    gpio_pull_up(TLV320_SDA_PIN);
    gpio_pull_up(TLV320_SCL_PIN);

    // Software reset. It returns the codec to page 0 whatever was cached.
    s_page = -1;
    if (!tlv320_select_page(0x00u)) return false;
    if (!tlv320_write_reg(0x01u, 0x01u)) return false;
    s_page = 0;
    sleep_ms(10);

    // PLL and DAC clock dividers from BCLK
    if (!tlv320_apply_clocks(tlv320_tier_for_rate(sample_freq))) return false;

    // Codec Interface Control 1: I2S (D7:D6=00), 32-bit word (D5:D4=11), BCLK/WCLK slave
    if (!tlv320_write_reg(0x1Bu, 0x30u)) return false;
    // Data-slot offset = 0
    if (!tlv320_write_reg(0x1Cu, 0x00u)) return false;
    // DAC processing block PRB_P1
    if (!tlv320_write_reg(0x3Cu, 0x01u)) return false;

    // Page 1: Analog routing, headphone and Class-D speaker drivers
    if (!tlv320_select_page(0x01u)) return false;

    // Headphone pop-removal: power-on time 800 ms, ramp-up 3.9 ms (default 0x4E)
    if (!tlv320_write_reg(0x21u, 0x4Eu)) return false;
    // Route DAC_L -> Left Mixer, DAC_R -> Right Mixer
    if (!tlv320_write_reg(0x23u, 0x44u)) return false;
    // Power up HPL and HPR drivers, 1.35 V common mode
    if (!tlv320_write_reg(0x1Fu, 0xC4u)) return false;
    // Route Left/Right analog volume to HPL/HPR at 0 dB
    if (!tlv320_write_reg(0x24u, 0x80u)) return false;
    if (!tlv320_write_reg(0x25u, 0x80u)) return false;
    // Unmute HPL and HPR drivers at 0 dB gain
    if (!tlv320_write_reg(0x28u, 0x06u)) return false;
    if (!tlv320_write_reg(0x29u, 0x06u)) return false;
    // Class-D speaker: not routed, driver muted, amplifier powered down.
    if (!tlv320_write_reg(0x26u, 0x7Fu)) return false;   // SPK analog volume: route off, -78 dB
    if (!tlv320_write_reg(0x2Au, 0x00u)) return false;   // SPK driver muted
    if (!tlv320_write_reg(0x20u, 0x06u)) return false;   // SPK amplifier powered down

    // Page 0: Power up DAC channels and unmute digital volume
    if (!tlv320_select_page(0x00u)) return false;
    // DAC_L & DAC_R powered up, L->L, R->R, soft-stepping enabled
    if (!tlv320_write_reg(0x3Fu, 0xD4u)) return false;
    // Digital volume 0.0 dB on both channels
    if (!tlv320_write_reg(0x41u, 0x00u)) return false;
    if (!tlv320_write_reg(0x42u, 0x00u)) return false;
    // Unmute DAC_L and DAC_R
    if (!tlv320_write_reg(0x40u, 0x00u)) return false;

    s_initialized = true;
    return true;
}

bool tlv320dac3100_set_sample_rate(uint32_t sample_freq)
{
    if (!s_initialized) return false;
    const int8_t tier = tlv320_tier_for_rate(sample_freq);
    if (tier == s_clock_tier) return true;

    // Mute digital DAC across the PLL relock to avoid clicks
    if (!tlv320_select_page(0x00u)) return false;
    (void)tlv320_write_reg(0x40u, 0x0Cu);
    const bool ok = tlv320_apply_clocks(tier);
    (void)tlv320_write_reg(0x40u, 0x00u);
    return ok;
}
