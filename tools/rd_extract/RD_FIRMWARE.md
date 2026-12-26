# How the MKS-20 firmware programs a note

Notes from reading the 8 KB program ROM of the sound CPU, kept because the
question they answer keeps coming back: **are the note descriptors in the ROM,
so the packs could be built without running an emulator?**

Short answer: the *inputs* are, the descriptors are not. The firmware
interpolates them, and [`rd_parse.py`](rd_parse.py) does the same arithmetic.

**This file describes behaviour and layout in our own words. It holds no
listing and no table contents from the ROM, and none belong here.** Addresses
are given so that anyone with their own ROM can check a statement: run
[`rd_dasm.py`](rd_dasm.py) on the program ROM that
[`rd_make_rom.py`](rd_make_rom.py) writes. Its opcode table is lifted from the
reference emulator's dispatch table, so the mnemonics are the ones that emulator
implements.

```bash
./rd_dasm.py ~/rdpiano/librdpiano/src/mcu.cpp /tmp/program.bin sweep
./rd_dasm.py ~/rdpiano/librdpiano/src/mcu.cpp /tmp/program.bin 0xed1a 60
```

Unless a section says otherwise, addresses are those of `RD200_B.bin`, the
firmware the reference emulator runs.

## The memory map, from the emulator

| Range | What |
|---|---|
| `$0000`–`$001f` | MCU registers (ports, timer) |
| `$0020`–`$0fff` | RAM |
| `$1000`–`$1fff` | **the sound chip** — writes go straight to it |
| `$4000`–`$bfff` | **the parameter ROM**, banked by a latch (2 bits) |
| `$c000`–`$ffff` | program ROM, 8 KB mirrored twice; the firmware runs in the `$e000` copy |

Vectors: `RESET=$e00f`, `ICF=$e121`, **`IRQ1=$ed1a`**.

RAM the rest of this file refers to:

| Address | What |
|---|---|
| `$0040 + voice` | the voice's velocity weight, kept from note-on |
| `$0070 + voice` | its counter of ten parts |
| `$0200 + (voice*10 + part)*6` | the six-byte part state |
| `$9f`, `$e1` / `$e2` | the note, as kept / the note and velocity as received |
| `$a5`, `$a7`, `$a9` | bases of the patch's velocity map, zone table, part blocks |
| `$ad`, `$af` | the current zone entry past its first byte, the current part block |
| `$c0` | the velocity weight; `$c1` the curve index made from it; `$c4` the layer offset |
| `$d1`, `$d2` | the interrupt's two interpolation weights |

## The path, end to end

1. Three bytes arrive from the main CPU: the note-on command, note, velocity.
2. **Velocity** indexes a 256-byte map at the head of the patch's parameters.
   One byte out, two jobs: bit 7 picks a coarse layer, bits 0–6 a fine position.
3. **Note** picks a zone, one of 99 entries of 21 bytes, which names a 70-byte
   part block — ten parts of seven bytes.
4. Each part's segment list pointer is offset by 0 or 2 from the layer bit and
   stored in the part state.
5. Each interrupt from the chip walks that list six bytes at a time, reads four
   corners and interpolates twice — one byte of the register pair straight over
   the weight, the other through a 64-byte curve.
6. A segment interpolating to zero ends the chain.

Nothing in that is timing. The durations the captured packs record are the
chip's own ramps, not the firmware's.

## The parameter ROM

```
parameter ROM
  +0                  3 bytes a patch: bank, and a 16-bit base   (MK-80; the
                                       MKS-20 keeps this in its program ROM)
  base                -> $a5   256 bytes   velocity map
  base + $100         -> $a7   99 x 21     zone table
                                  +0       part-block index
                                  +1..     ten 16-bit pitches
  base + $91f         -> $a9   n x 70      part blocks
                                  ten records of seven:
                                  +0..1    wave address
                                  +2..3    segment list  -> six bytes an entry
                                  +4,+5    curve selectors, hard and soft layer
                                  +6       forced-release rate
```

The program-change handler (`$e19b`) sets this up: it takes the low three bits
as the patch number, reads that patch's three-byte entry with the bank latch at
zero, switches to the bank named in it and derives the three bases by adding
`$100` and then `$81f`. An entry resolves to a ROM offset as
`(address - $4000) | (bank << 15)`.

**Checked against the MK-80 ROM.** Resolving its eight entries gives, byte for
byte, the MK-80 half of the `patchToOffset` table the reference emulator carries
hard-coded. The offsets are in the build commands in
[the instrument's README](../../instruments/PicoFaceRD/README.md).

### The MKS-20's patch table is somewhere else

It selects patches with command `$40`, not `$30`, and its table is in **its own
program ROM** at `$e82b`. Same three-byte shape, one twist: of the first byte,
**bits 0–1 are the parameter bank and bit 2 is the sample set**. Both of the
emulator's hard-coded tables, `patchToOffset` and `patchToRomSet`, fall out of
this one, all eight patches in both columns.

## Commands from the main CPU

This MCU never sees MIDI. It is the sound CPU of a pair, and the main CPU hands
it byte commands over port 1. The `ICF` handler (`$e121`) is that interface. It
dispatches on the high nibble through a table at `$e16e`, which is why a
recursive descent from the vectors reaches only 9 % of the ROM.

Four commands are certain, because the reference emulator synthesises them in
`Mcu::sendMidiCmd`: `$30` program change, `$50` sustain, `$b0` note off
(`$e556`) and `$c0` **note on** (`$e5a1`).

A command with bit 7 set is followed by two data bytes, each taken with a strobe
and acknowledge handshake at `$e157`. The emulator corroborates it: its
`read_byte` pops the command queue at exactly three program counters. For
note-on they are the note, then the velocity.

## Velocity

Note-on looks the velocity up in the map at `$a5`. One of two mappings applies,
by a flag in `$a1`: the velocity itself, or the velocity scaled by 247/256 into
the second half of the map. The result is `$c0`, stored per voice at
`$0040 + voice`, and everything else comes from it:

| | |
|---|---|
| straight weight, `$d1` | `($c0 << 1) & $ff` |
| curve index, `$c1` | `(($c0 << 1) & $ff) >> 2` |
| curve weight, `$d2` | `curve[$c1]` |
| layer offset, `$c4` | 2 if bit 7 of `$c0` is set, else 0 |

The shift discards bit 7, so the two jobs of the byte do not overlap: bits 0–6
are the position, bit 7 the layer.

**The curves** are 64 bytes each, sixteen of them, `$40` apart from `$f049` in
the program ROM, reached through a pointer table at `$ed9d`. The first is a
straight ramp. A part's record picks its curve with `+4` in the hard layer and
`+5` in the soft one; the selector is a byte offset into the pointer table, so
twice the curve's index. The indices used across a bank are 0..3 and 13..15, so
a build that stores only eight curves loses most of the ones in use.

**The note does not enter the interpolation at all**, only through the zone.
That is why neighbouring notes can come out byte-identical, and why there are
only 24 distinct wave assignments across 88 keys.

## The note becomes a zone

**Zone = note − 15, folded by octaves into 0…98** (`$e60f`). Ninety-nine values,
which is `$81f / 21` exactly — the zone table's own size, arrived at from the
other direction.

For the keyboard the machine has, 21 to 108, that is zones 6 to 93 and the
folding never runs; it catches anything outside 15…113. Eighty-eight keys,
eighty-eight zones, one each — and the 74 distinct segment chains the packs show
mean some of those zones point at the same list.

A zone entry (`$e80b`) is one part-block index and ten 16-bit pitches, 21 bytes.
Each pitch is stored twice: into the part state, and with the global tuning from
the `$e0` command added into the frame handed to the chip. So the ROM carries an
absolute pitch per part per zone; nothing is transposed at play time.

## Programming a note

A part block is ten records of seven bytes, laid out as above; the 70 is the
very multiplier the block is addressed with. The wave address goes to chip
fields 2 and 3 (`$e88d`), with an offset added to its low byte.

Note-on writes all ten parts explicitly rather than looping: voice chip base
`$1000 + voice * $100`, one part every sixteen bytes, the envelope pair in
fields 4 and 5 (`$e955` to `$eb05`). A null segment list pointer means the part
is unused. The interpolation is a subroutine at `$eb16`, called once per part
for the first segment; the interrupt repeats the same maths inline for every
segment after that.

The part state:

| Offset | From |
|---|---|
| `+0` | record byte 6, the forced-release rate |
| `+1` | the curve weight — the interrupt's `$d2` |
| `+2..3` | the segment list pointer, offset once by the layer bit |
| `+4..5` | the pitch, out of the zone entry |

Ten parts a voice, sixty bytes a voice. Note-on computes that as `voice * 60`,
the interrupt by multiplying `voice * 16` by `$a0` and keeping the high byte.
The two agree for every voice and part.

## The interrupt is where the descriptors come from

`IRQ1` fires when a part finishes an envelope segment, and the handler programs
the next one. That is exactly the event the capture records, so this routine
*is* the descriptor generator. It reads from `$1000` which voice (high nibble)
and part (low nibble) is meant, gives up if the part's list pointer is null,
advances the pointer by six and stores it back.

An entry holds six corner values and the layer offset decides which four apply:
bytes 0–3 or bytes 2–5. The offset is applied once, to the starting pointer, so
it persists for the whole chain while the stride stays six. With `c` pointing
at the four:

```
speed = (c[1] * (256 - d1) + c[3] * d1) >> 8     straight weight
dest  = (c[0] * (256 - d2) + c[2] * d2) >> 8     curve weight
```

**Two independent linear interpolations, not one bilinear one.** The pair goes
to chip fields 4 and 5.

**Confirmed against measurement.** Patch 0, note 60, part 0, segment 2: one pair
of corners with the straight curve reproduces the captured `dest` at all four
velocities, 40 / 80 / 110 / 127. This also accounts for what the packs show:

- **Nothing matches a byte search.** The outputs are interpolates.
- **The velocity layers differ by a constant additive offset.** A linear blend
  does exactly that, and the chip's levels are logarithmic, so a blend is a gain.
- **Neighbouring notes are byte-identical**, timestamps included: they share
  their lists. 27 % of all 5632 captured entries are distinct.

## Release

**The captured release is the last entry of the segment list, interpolated like
every other one.** It moves with the velocity *and* with the note, which a
constant from a release routine could not. A segment whose destination
interpolates to zero ends the chain, and the interrupt then clears the list
pointer. `rd_analyze` files it under `release_segments` because it lands after
note-off, not because the firmware treats it differently.

Two routines look like a release and are something else:

| | |
|---|---|
| `$e6d7` | a **forced release**: every part ramps to zero at a rate out of state `+0`, halved into the range `$80…$bf` |
| `$ebbf` | the end of **note-off**: clears the list pointer, which takes the interrupt out of the chain, and resets the ten-part counter |

`$ebbf` also derives a value of 0 to 3: the complement of the velocity weight's
top two bits, masked per patch and stored four times over into `$c6`…`$cd`. The
mask comes from a second per-patch table in the program ROM at `$e254`, three
bytes a patch: the mask, and a word used further on. **Only the three pianos
have a non-zero entry**, which is what a damper would do on instruments that
have none.

## Three sound-CPU firmwares

`RD200_B.bin`, `mks20_cpub_1.0.bin` and `MKS20_B.BIN` are three different 8 KB
ROMs. The reference emulator loads the first and plays MKS-20 sample and
parameter ROMs with it; its `read_byte` says so: *"HACK: only works with the
RD200 ROM"*. All three boot at `$e00f` and dispatch the same way, from different
addresses:

| ROM | ICF | IRQ1 | dispatch table |
|---|---|---|---|
| `RD200_B.bin` | `$e121` | `$ed1a` | `$e16e` |
| `MKS20_B.BIN` | `$e120` | `$e78b` | `$e164` |
| `mks20_cpub_1.0.bin` | `$e0dd` | `$e748` | `$e121` |

Does a real MKS-20 read its own parameter ROM the same way? **Where it counts,
yes.** The entry sizes, the block sizes and the offsets of the bases are the
same in all three, and so are the interpolation and the layer rule. Four things
differ, and none of them reaches the sound:

- **The RAM.** The MKS-20 indexes its part state flat by the chip's raw id,
  sixteen slots a voice where ten are used, and keeps the velocity weights at
  `$0055`. The RD-200's is the tighter, later arrangement.
- **Where the layer offset is applied.** The MKS-20 adds it inside the
  interrupt, every time; the RD-200 once, at note-on.
- **The command set.** The MKS-20 has no program change, no note off and no
  sustain here; its main CPU does that work.
- **The velocity curves.** Of the eight compared, the straight ramp is
  identical and the other seven differ by **at most 2 out of 252**, mean 0.05 to
  0.42. The two MKS-20 ROMs agree with each other exactly, so it is the RD-200
  that was retuned. Building patch 0 both ways gives **25,539 segments, not one
  different**.

So the packs this repository builds are what an MKS-20 would play.

## What is still open

What the pianos' four-level damper drives: where `$c6`…`$cd` and the word beside
the mask are read has not been followed. Nothing on the envelope path itself is
open.

**The timestamps are not in the ROM and need not be.** A segment lasts however
long the chip takes to ramp from the previous destination to this one, which
`RdNewEngine` and `rd_parse.py` compute.
