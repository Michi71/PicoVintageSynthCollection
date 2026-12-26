# Host tests

Every engine here compiles for the host as well as for the RP2350, which is how
most of them were developed: audition a change on the Mac, then flash. The
scripts build the **unmodified** instrument sources - the only difference is a
`-D..._HOST_BUILD` guard that swaps the Pico audio subsystem for CoreAudio.

Run them from anywhere; each script locates the repository itself. The binaries
land next to their script and are gitignored.

**`run_all.sh` runs every test that needs neither a sound card, a MIDI port nor
a ROM set** - the "nothing" rows of the table plus the three renders below it -
and exits with the number of failures. CI runs exactly that
(`.github/workflows/build.yml`, job *Host tests*) on every push and pull
request, and a release is only published when it is green alongside the eight
firmware builds. Before opening a PR:

```bash
tools/host_tests/run_all.sh            # all of them, about 20 s on a Mac
tools/host_tests/run_all.sh d5 ui_kit  # just these
```

Logs go to `_out/<name>.log`; the CI job uploads them together with the rendered
panel frames, so a GUI change can be looked at from the PR without a board.

| Directory | Needs | What it does |
|---|---|---|
| [`../rom_guard/`](../rom_guard/README.md) | nothing | `rom_guard` in `run_all.sh`: the rules that keep ROMs and recordings out of the repository, and all tracked files checked against them. |
| [`veeprom/`](veeprom/) | nothing | unit test of the core's virtual EEPROM: wear levelling, CRC, oversize rejection, 1000 saves. Prints PASS/FAIL per case. This one covers `core/`, not an instrument. |
| [`yc/`](yc/) | nothing | renders a chord through the YC organ engine to a stereo WAV next to the binary and pins: finite and audible, rotary FAST tells left from right, rotary OFF is mono bit for bit, pitch bend ±2 semitones on the cached increments with an exact return to centre, expression and channel volume in the master gain. Prints pass/FAIL per case. |
| [`d5/`](d5/) | nothing | pins two D-50 laws read from the firmware: the PCM pitch (every sample advances at f/250 words per output sample) with synthetic cycles, and the TVF base cutoff (2 × panel + 54 chip units, capped by the pitch) through the harmonic profile of a sawtooth. Prints pass/FAIL per case. |
| [`d5_store/`](d5_store/) | nothing | PicoFaceD5's memory for received patches: the real instrument from SysEx to panel on a simulated flash, with an invented patch bank. Pins when it writes and when not (key held, nothing changed, temporary area), the power cycle, replacing the oldest, resetting from the Memory page, a damaged sector, power lost between two sectors and a flash that refuses. Renders the Memory page as frames. |
| [`m1_sysex/`](m1_sysex/) | nothing (the factory preload, if in `instruments/PicoFaceM1/roms`) | PicoFaceM1's SysEx layer fed in random-sized pieces as USB and DIN deliver them: an ALL PROGRAM dump as presetpatch.com sends it (16 350 bytes), requests answered and decoded back, the edit-buffer dump, global data, write requests, short, protected, card and foreign messages, a dump cut by a status byte, device inquiry; with the preload present also Korg's own ALL DATA file. Prints pass/FAIL per case. |
| [`m1_engine_test/`](m1_engine_test/) | an M1 ROM set | engine renders to WAV, the effect-RAM layout check over all 33 types (`fxcheck`), the panel rendered to PBM with a navigation check (`build_ui.sh`), and comparisons against the analysis' Python reference (outside this repository). Not in CI. |
| [`ob/`](ob/) | nothing | regression checks on the OB-X engine - pitch bend ranges, LFO->cutoff without LFO->pitch, mod lever vibrato, all presets finite, the randomiser's bounds and undo - plus a WAV render. Prints pass/FAIL per case. |
| [`ob/build_ob_ui.sh`](ob/) | nothing | PicoFaceOB's Randomize screen through the real instrument: vary, undo, depth, full random and the CC 31 switch, compared through the settings record. Six frames. |
| [`yc_sysex/`](yc_sysex/) | nothing | PicoFaceYC's MIDI layer from the wire into the engine: the real `midi_reface.cpp` on the shared reface layer, the ring drained through the firmware's own `yc_ipc_apply()`. Pins the identity bytes and model byte from the Yamaha data list, the three-block TG bulk dump with byte counts and checksums, an editor's dump reaching every parameter, range clamping, Parameter Change/Request, pitch bend, mod wheel, volume, expression, sustain, reset and all-sound-off. Prints pass/FAIL per case. |
| [`dx_sysex/`](dx_sysex/) | nothing | round trip through PicoFaceDX's SysEx layer and the shared reface layer under it (`core/src/reface/reface_midi.cpp`), both directions: a voice dump requested by an editor is parsed back and compared byte for byte, a voice sent by an editor is compared against what reaches the engine, and the SYSTEM block, checksum, omni and velocity-0 handling that CP and YC share with the DX are pinned. Prints pass/FAIL per case. |
| [`j6/build_ui.sh`](j6/) | nothing | drives `J6_Controller` and the patch store through a scripted panel session - menu navigation, patch save/load, the free-slot rule. |
| [`ui/`](ui/README.md) | nothing | renders the shared UI kit's panels to PBM frames through the real u8g2 - the README sheets come from here. `run_all.sh` checks that every frame is written. |
| [`md/build_md_ui.sh`](md/) | nothing | the same for the real `MD_Controller`: seven of its pages as frames. |
| [`cm/build_cm_ui.sh`](cm/) | nothing | the same for PicoFaceCM: the real `CM_Controller`, drawn with the firmware's own page code, on a stand-in for the module (the engine needs a ROM set); ten frames and a round trip of the settings. |
| [`cm/build_cm_panel.sh`](cm/) | a CM-32L ROM set (skips without) | PicoFaceCM's panel against the real engine: every value is turned and the module's memory read back, and level, pan, the reverb switch and the channel layout are measured in the rendered audio. |
| [`vs/`](vs/) | Python 3 with numpy | PicoFaceVS without any ROM: generates the engine's data from the harmonic table and the generating rules, then checks the program format (pack, unpack, dump and load back), every entry of the edit parameter list against its field's width, the arpeggiator's two sequences (latch, Layer, the split settings including Dual, auto-latch, mono voicing), the user waves (the 192-byte record, the firmware's wave mix at corners and harmonics, the band-limited levels against a DFT), and the real `VS_Controller` through a scripted panel session - joystick, MIDI channel, edit, Write, Edit Waveform, the flash mirror of programs and waves on a simulated flash, dumps sent, requested and read back, the sample dump standard in both directions with its handshake, the MIDI receive modes, parameters over MIDI in and out, overflow, the arpeggiator channel and transpose, the cartridge, factory reset. Renders 27 of its screens as frames. |
| [`cp/build_render.sh`](cp/README.md) | nothing | offline render of one note through the mdaEPiano engine; `run_all.sh` plays each of the six voices and fails on a silent one. `ab_compare.py` compares two such renders, which is how a sample-set change is checked. |
| [`cp/`](cp/README.md) | portmidi | plays the mdaEPiano engine, with or without the reface CP effect chain, over CoreAudio. |
| `mt/build_mt.sh` | nothing | offline render of the PicoFaceMT tape engine with its sample bank: `mt_engine_test out.wav --score demo --track 0.5`, `--list` for instruments and parameters. `run_all.sh` renders each track, all voices at once and a note past the tape limit, and fails on a silent or runaway render. `mt/build_mt_ui.sh` builds `mt_ui_shots`, which draws the tape pages with every bank name as PBM frames - a name too long for its cell shows there. |
| [`j6/build_juno.sh`](j6/) | portmidi | plays the Juno engine over CoreAudio. |
| [`md/`](md/) | portmidi | plays the Minimoog engine over CoreAudio. |
| [`sm/`](sm/) | portmidi | plays the Solina engine over CoreAudio. |

```bash
brew install portmidi     # only for the four CoreAudio ones
tools/host_tests/veeprom/build_veeprom.sh
tools/host_tests/md/build_moog.sh && tools/host_tests/md/moog_test
```

## shim/

`shim/` holds the two things a host build needs that the Pico SDK would
otherwise provide: a stand-in `pico/stdlib.h` and no-op implementations of the
DIN MIDI transport. They exist because instrument controllers mirror panel edits
to both MIDI wires now, so `core/include/midi_serial.h` follows a controller
into the host build even though nothing is transmitted there. Link
`shim/host_midi_serial.cpp` into any host test that pulls in a controller;
engine-only tests do not need it.

## Not migrated

The compiled binaries and the rendered reference WAV from the original
repositories are not here - they are build output. The Solina project also
carried six WAV recordings demonstrating ensemble width and phaser settings;
at 10 MB of uncompressed audio that GitHub will not play inline, they stayed
behind.
