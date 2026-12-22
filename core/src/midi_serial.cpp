// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71

#include "midi_serial.h"
#include "hardware/uart.h"
#include "hardware/irq.h"
#include "hardware/gpio.h"

// DIN MIDI is 31250 baud, 8N1, no flow control.
static constexpr uint32_t kMidiBaud = 31250;
#define MIDI_UART uart1

// Lock-free SPSC ring: written by the RX interrupt, read by process().
// 256 bytes is a good 80 ms of MIDI at full rate - far more than any blocking
// menu screen holds the main loop.
static constexpr uint16_t kRxRingSize = 256;
static volatile uint8_t  s_rx[kRxRingSize];
static volatile uint16_t s_rxHead = 0;      // written by the IRQ
static volatile uint16_t s_rxTail = 0;      // written by process()
static volatile uint32_t s_rxDropped = 0;   // diagnostics: ring was full

// Transmit ring, drained by process() into the 32-byte hardware FIFO. Written
// and read from the main loop only, so no volatile and no IRQ interaction.
// 512 bytes holds two full reface DX voice dumps: the wire needs 77 ms for one
// of them, so a second request can arrive while the first is still going out.
static constexpr uint16_t kTxRingSize = 512;
static uint8_t  s_tx[kTxRingSize];
static uint16_t s_txHead = 0;      // read position
static uint16_t s_txCount = 0;     // bytes queued
static uint32_t s_txDropped = 0;   // diagnostics: messages that did not fit

// Kept RAM resident and tiny - it only moves bytes, all parsing happens in process().
static void __not_in_flash_func(midi_uart_irq)()
{
    while (uart_is_readable(MIDI_UART)) {
        const uint8_t b = uart_getc(MIDI_UART);
        const uint16_t next = (uint16_t)((s_rxHead + 1) % kRxRingSize);
        if (next != s_rxTail) {
            s_rx[s_rxHead] = b;
            s_rxHead = next;
        } else {
            s_rxDropped++;   // dropping is better than blocking in an IRQ
        }
    }
}

MIDISerial& midiSerial()
{
    static MIDISerial instance;
    return instance;
}

void MIDISerial::init()
{
    uart_init(MIDI_UART, kMidiBaud);
#if defined(PICOFACE_BOARD_FRUIT_JAM)
    // GP10 carries UART1 TX only on the alternate UART function (RP2350's
    // UART_AUX); UART_FUNCSEL_NUM picks it from the pin number.
    gpio_set_function(PIN_MIDI_TX, UART_FUNCSEL_NUM(MIDI_UART, PIN_MIDI_TX));
    gpio_set_function(PIN_MIDI_RX, UART_FUNCSEL_NUM(MIDI_UART, PIN_MIDI_RX));
#else
    gpio_set_function(PIN_MIDI_TX, GPIO_FUNC_UART);
    gpio_set_function(PIN_MIDI_RX, GPIO_FUNC_UART);
#endif

    // Two pad settings the function select does not make -- it deliberately
    // leaves the pad controls alone -- and that hardware/README.md asks of the
    // firmware by name, because neither is visible from the schematic.
    //
    // RX: the RP2350 comes out of reset with its internal pull-down enabled on
    // every GPIO (PADS_BANK0 reset value 0x116, PDE=1), and that would divide
    // the 4k7 pull-up the H11L1's open collector and the bus MIDI RX share.
#if defined(PICOFACE_BOARD_FRUIT_JAM)
    // The Fruit Jam has no MIDI input circuit, so with nothing wired to A1
    // the pin would float and noise on it would be parsed as MIDI. The
    // internal pull-up holds the line idle; it is weak enough (tens of kOhm) to
    // sit beside the pull-up of an interface that is connected.
    gpio_pull_up(PIN_MIDI_RX);
#else
    gpio_disable_pulls(PIN_MIDI_RX);
#endif

    // TX: MIDI out is a current loop, and the pads come up at 4 mA (DRIVE_RESET
    // = DRIVE_VALUE_4MA). The 33R/33R output pair puts about 4.1 mA worst case
    // through the pin, more in the typical case -- at or over what the default
    // is rated for, so VOL climbs and the loop current falls by an amount that
    // depends on the part and the temperature.
    gpio_set_drive_strength(PIN_MIDI_TX, GPIO_DRIVE_STRENGTH_12MA);

    uart_set_hw_flow(MIDI_UART, false, false);
    uart_set_format(MIDI_UART, 8, 1, UART_PARITY_NONE);
    uart_set_fifo_enabled(MIDI_UART, true);

    const int irq = (MIDI_UART == uart0) ? UART0_IRQ : UART1_IRQ;
    irq_set_exclusive_handler(irq, midi_uart_irq);
    irq_set_enabled(irq, true);
    uart_set_irq_enables(MIDI_UART, true, false);   // RX only; TX is polled

    // Below the audio DMA but above USB - a dropped MIDI byte is a stuck note.
    irq_set_priority(irq, 0x40);
}

// Queue only - see the note in the header. The old version called
// uart_putc_raw() in a loop, which busy-waits whenever the 32-byte TX FIFO is
// full. That is invisible for the 3-byte channel messages it was written for
// and ruinous for a SysEx bulk dump, which is longer than the FIFO by an order
// of magnitude and stalls the audio producer for as long as the wire needs.
uint16_t MIDISerial::txFree() const
{
    return (uint16_t)(kTxRingSize - s_txCount);
}

void MIDISerial::write(const uint8_t* data, uint16_t len)
{
    if (!data || len == 0) {
        return;
    }

    // All or nothing: half a SysEx on the wire is worse for a receiver than a
    // missing one, and a chopped channel message would corrupt running status.
    if ((uint16_t)(kTxRingSize - s_txCount) < len) {
        s_txDropped++;
        return;
    }

    uint16_t w = (uint16_t)((s_txHead + s_txCount) % kTxRingSize);
    for (uint16_t i = 0; i < len; ++i) {
        s_tx[w] = data[i];
        if (++w == kTxRingSize) w = 0;
    }
    s_txCount = (uint16_t)(s_txCount + len);

    // Prime the hardware FIFO now so a short message still leaves immediately
    // rather than waiting for the next process().
    txPump();
}

// Top up the hardware FIFO with whatever it will take. uart_is_writable() is
// the whole point: it never waits, so a dump trickles out across as many main
// loop iterations as 31250 baud needs while the audio producer keeps running.
void MIDISerial::txPump()
{
    while (s_txCount > 0 && uart_is_writable(MIDI_UART)) {
        uart_get_hw(MIDI_UART)->dr = s_tx[s_txHead];
        if (++s_txHead == kTxRingSize) s_txHead = 0;
        s_txCount--;
    }
}

void MIDISerial::sendNoteOn(uint8_t ch, uint8_t note, uint8_t vel)
{
    const uint8_t msg[3] = {
        (uint8_t)(0x90 | (ch & 0x0F)),
        (uint8_t)(note & 0x7F),
        (uint8_t)(vel & 0x7F)
    };
    write(msg, 3);
}

void MIDISerial::sendNoteOff(uint8_t ch, uint8_t note, uint8_t vel)
{
    const uint8_t msg[3] = {
        (uint8_t)(0x80 | (ch & 0x0F)),
        (uint8_t)(note & 0x7F),
        (uint8_t)(vel & 0x7F)
    };
    write(msg, 3);
}

void MIDISerial::sendControlChange(uint8_t ch, uint8_t cc, uint8_t value)
{
    const uint8_t msg[3] = {
        (uint8_t)(0xB0 | (ch & 0x0F)),
        (uint8_t)(cc & 0x7F),
        (uint8_t)(value & 0x7F)
    };
    write(msg, 3);
}

void MIDISerial::sendProgramChange(uint8_t ch, uint8_t program)
{
    const uint8_t msg[2] = {
        (uint8_t)(0xC0 | (ch & 0x0F)),
        (uint8_t)(program & 0x7F)
    };
    write(msg, 2);
}

void MIDISerial::sendPitchBend(uint8_t ch, uint16_t value14)
{
    const uint8_t msg[3] = {
        (uint8_t)(0xE0 | (ch & 0x0F)),
        (uint8_t)(value14 & 0x7F),
        (uint8_t)((value14 >> 7) & 0x7F)
    };
    write(msg, 3);
}

void MIDISerial::process()
{
    // Transmit first: this is the one place per main loop iteration that keeps
    // a queued dump moving, and it must run whether or not anything arrived.
    txPump();

    while (s_rxTail != s_rxHead) {
        const uint8_t b = s_rx[s_rxTail];
        s_rxTail = (uint16_t)((s_rxTail + 1) % kRxRingSize);

        // real-time bytes may appear anywhere, even between the data bytes
        // of another message, and must not disturb the running status
        if (b >= 0xF8) {
            if (realtimeCb_) {
                realtimeCb_(b);
            }
            continue;
        }

        if (b == 0xF7) {
            if (inSysEx_) {
                if (sysexStreamCb_) {
                    sysexStreamCb_(&b, 1);
                }
                if (sysexCb_) {
                    sysexCb_(sysex_, sysexLen_);
                }
                inSysEx_ = false;
            }
            continue;
        }

        if (b >= 0x80) {
            if (b == 0xF0) {
                inSysEx_  = true;
                sysexLen_ = 0;
                if (sysexStreamCb_) {
                    sysexStreamCb_(&b, 1);
                }
                // a System Common message cancels running status
                status_ = 0;
                continue;
            }
            if (b >= 0xF1) { // 0xF1..0xF6
                status_  = 0;
                inSysEx_ = false;
                continue;
            }
            // channel voice message: this becomes the new running status
            inSysEx_  = false;
            status_   = b;
            dataLen_  = 0;
            // Program Change and Channel Aftertouch carry a single data byte
            dataNeeded_ = ((b & 0xF0) == 0xC0 || (b & 0xF0) == 0xD0) ? 1 : 2;
            if (activityCb_) {
                activityCb_();
            }
            continue;
        }

        if (inSysEx_) {
            if (sysexStreamCb_) {
                sysexStreamCb_(&b, 1);
            }
            // an oversized dump is truncated rather than smashing the stack
            if (sysexLen_ < kSysExMax) {
                sysex_[sysexLen_++] = b;
            }
            continue;
        }

        // data without a preceding status byte - we joined the stream mid-message
        if (status_ == 0) {
            continue;
        }

        data_[dataLen_++] = b;
        if (dataLen_ == dataNeeded_) {
            dispatch();
            // dataLen_ back to 0, not status_ - that is exactly what running status means
            dataLen_ = 0;
        }
    }
}

void MIDISerial::dispatch()
{
    const uint8_t type = status_ & 0xF0;
    const uint8_t ch   = status_ & 0x0F;

    switch (type) {
        case 0x80:
            if (noteOffCb_) {
                noteOffCb_(data_[0], data_[1], ch);
            }
            break;

        case 0x90:
            // note-on with velocity 0 is the classic note-off, required for
            // running status to be useful
            if (data_[1] == 0) {
                if (noteOffCb_) {
                    noteOffCb_(data_[0], 0, ch);
                }
            } else {
                if (noteOnCb_) {
                    noteOnCb_(data_[0], data_[1], ch);
                }
            }
            break;

        case 0xB0:
            if (ccCb_) {
                ccCb_(data_[0], data_[1], ch);
            }
            break;

        case 0xC0:
            if (programChangeCb_) {
                programChangeCb_(data_[0], ch);
            }
            break;

        case 0xD0:
            if (channelPressureCb_) {
                channelPressureCb_(data_[0], ch);
            }
            break;

        case 0xE0:
            if (pitchBendCb_) {
                pitchBendCb_((uint16_t)(data_[0] | (data_[1] << 7)), ch);
            }
            break;

        default:
            // poly aftertouch is not used by any instrument here
            break;
    }
}
