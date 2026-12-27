# Radio-86RK and its family

Core id `radio86rk` supports the Radio-86RK (32K and 16K RAM), the Mikrosha, the Apogey BK-01 and the Partner 01.01, which
has a section of its own (§12).

## 1. Status

Built (2026-12-14):
- **Models and ROMs.** Four models as a `model` sync setting, each with its monitor and character
  generator from the firmware manager: Radio-86RK (32K, default), Radio-86RK 16K, Mikrosha and Apogey
  BK-01. The monitor is overlaid on low RAM at reset as on MAME, and the first access to the top of memory
  removes the shadow.
- **CPU and timing.** The new shared Intel 8080 (`src/devices/cpu/i8080`, superzazu's core ported as a
  `Link` template, with INTE/HLDA and interrupt input) at 16 MHz / 9, instruction T-states and the
  four superzazu exercisers passing (TST8080 4924 cycles, CPUTEST 255,653,383, 8080PRE 7,817 and
  8080EXM 23,803,381,171). The 8275 character clock is 16 MHz / 12 (6 pixels a character); the frame
  is 86 characters x 310 lines = 319,920 master ticks = 50.0125 Hz (`refresh_rate()` is the exact
  rational 16,000,000 / 319,920).
- **Video and DMA.** The new shared Intel 8275 (`src/devices/video/i8275`) with row buffers, field and
  character attributes, cursor/blink, status flags and DMA requests, and the new shared Intel 8257
  (`src/devices/io/i8257`) with its reverse read/write mode; channel 2 moves a byte from screen RAM to
  the 8275 while the CPU is held (HOLD/HLDA). The picture is the 8275's active 78 x 30 character area
  (468 x 300 pixels, 4:3 through `VideoView`'s virtual size): the monitor's 64 x 25 text sits centred
  in the blank border, not cropped to the text area. The 8275 can also raise its interrupt line; the
  MAME Radio-86RK wiring does not connect it to the CPU.
- **Keyboard.** The 8255 matrix (8 lines x 8 bits, port C's three modifiers and the tape input), Radio-86RK
  and Mikrosha wirings, all keys named by their Latin legends, Cyrillic JCUKEN legends on the on-screen
  keys, six-row `.osk.radio86rk` keyboard, `default_bindings()`, Reset/Power and the tape controls.
- **Sound.** The Apogey BK-01's three 8253 timer outputs summed to its speaker through `StereoSynth`
  at 16 MHz (the master clock; 600 frames give 11.997 s at 48 kHz, the exact frame count); since
  2026-12-27 also the Radio-86RK's speaker on the 8080's INTE and the Mikrosha's on its timer. The cassette output is recorded into the deck.
- **Tape.** `.rk`, `.rkr`, `.rka`, `.rku`, `.rks`, `.rko`, `.rkp`, `.rkm`, `.rk8`, `.gam`, `.g16` and
  `.pki` (MAME's `rk_cas.cpp` waveform), plus WAV and CSW, on a `TapeDeck`. The monitor's `I` (input)
  loads a file's header start/end/checksum into memory and `O` (output) writes a program back; loader
  acceleration (sync setting, on by default) skips the monitor's edge-wait and delay loop passes,
  moving the tape along by the same time, so every bit is still decoded from the signal; a test
  checks that accelerated and real-time loads produce identical memory. Recording (`Record Tape`)
  captures the port C bit 0 signal and `MediaBay::written` returns it as CSW; a test records an `O`
  save and loads it back with `I`. BASIC loaded from tape answers `PRINT 6*7` with 42 on all four
  models.
- **Services.** MemoryDomains (RAM, ROM, Character ROM and System Bus), Debuggable, Disassembler
  ("8080"), Tracer, ExecHooks (exec, step, port-write, RAM-access data reads/writes only),
  OnScreenKeyboard, TapeDeck, DriveLight, MediaBay. Versioned savestates replay deterministically.
- **Not done / open items.** MAME's variants Radio-86RK 4K, Spektr, MS7007, KR-03, Impuls and Mikron
  are not built. The 8276 differences and double-spaced rows are not in the shared
  8275. The Mikrosha cartridge/ROM-disk port is not built. The CPU is instruction-stepped (superzazu's
  model) with its T-state counts; HOLD freezes it between instructions rather than mid-instruction.

## 2. The machines

| `model` | Machine | Monitor / chargen | RAM | Display |
|---|---|---|---|---|
| `Radio-86RK` (default) | Radio-86RK, 32K | `bios.rom` 2K (mirrored to 4K), `radio86.fnt` 1K | &0000-&7FFF | 78 x 30 cells, 50 Hz, 3 grey levels |
| `Radio-86RK 16K` | Radio-86RK, 16K | `rk86.16k` 2K, `radio86.fnt` 1K | &0000-&3FFF (screen at &3600) | as above |
| `Mikrosha` | Mikrosha | `mikrosha.rom` 2K, `mikrosha.fnt` 2K (two pages) | &0000-&7FFF | as above, 2 font pages |
| `Apogey BK-01` | Apogey BK-01 | `apogee.rom` 4K, `apogee.fnt` 2K (two pages by GPA0) | &0000-&EBFF, screen at &E1D0 | as above, 8253 speaker |

## 3. Hardware as emulated

- **Memory maps.** Radio-86RK: RAM &0000-&7FFF (16K model &0000-&3FFF; &4000-&7FFF reads &FF as
  MAME's unconnected status), PPI &8000-&9FFF (low two bits select), 8275 &C000-&DFFF (low bit
  selects), 8257 &E000-&FFFF writes (offset from &E000), monitor ROM &F000-&FFFF. Mikrosha: RAM
  &0000-&7FFF, PPI1 &C000-&C7FF, PPI2 &C800-&CFFF, 8275 &D000-&D7FF, 8253 &D800-&DFFF, monitor ROM
  &F800-&FFFF and 8257 &F800-&FFFF writes. Apogey: RAM &0000-&EBFF, 8253 &EC00-&ECFF, PPI &ED00-&EDFF,
  8275 &EF00-&EFFF, 8257 &F000-&F0FF writes and monitor ROM &F000-&FFFF. At reset the monitor is
  copied over low RAM (the 16K/32K Radio-86RK's 4K region is its 2K monitor twice; the Apogey's low
  4K comes from the upper half of its 4K ROM); the first access to &F000-&FFFF removes the shadow.
- **I/O ports.** On the Radio-86RK, 16K and Mikrosha the 8080's `IN`/`OUT` map to memory at
  `(port << 8) | port` as MAME's `radio_io_r/w`; the Apogey has no I/O map.
- **PPI.** Radio-86RK/Apogey: port A writes the keyboard line mask (active low), port B reads the
  selected lines, port C's upper nibble reads the modifiers (Shift bit 5, Ctrl bit 6, Rus/Lat bit 7)
  and the tape input (bit 4, high when stopped or the signal is high), and its bit 0 drives the tape
  output. Mikrosha swaps ports A and B for the keyboard (A reads, B writes) and puts Rus/Lat/Ctrl/Shift
  on port C bits 5/6/7 respectively; its PPI2 port B bit 7 selects the font page. The shared
  `Ppi8255` gained an optional `ppi_port_b_output` callback (with `requires`) for these machines.
- **Video.** The 8275 is programmed by the monitors for 78 characters a row, 30 rows of 10 scanlines,
  8 HRTC characters (86 per line, 31 lines with VRTC) and a screen buffer in main RAM (the 8257 reads
  it on channel 2 with the transfer mode swapped). The character generator is read as MAME's
  callbacks do: 6 of the 8 bits per byte, inverted, with video suppression, light-enable, reverse
  video and highlight; the palette is black, grey (&A0) and white. The monitor text is 64 x 25
  characters placed with a border inside the 78 x 30 area; the frame's active area is 468 x 300 and
  is shown 4:3.
- **Sound.** The Apogey's 8253 channels 0-2 are clocked at the CPU clock and their outputs summed into
  four speaker levels (-10000, -3333, 3333, 10000) as deltas in `StereoSynth` at 16 MHz. The
  Radio-86RK's speaker is on the 8080's INTE: a program sounds it with EI and DI. The Mikrosha's is
  on the 8253's third channel, which counts the CPU's clock while port C bit 2 is high and is heard
  while bit 1 is. MAME has neither; both are as Emu80 (V. Pykhonin) has them.
- **The Apogey's second character set** is chosen by INTE too, as in Emu80. MAME has GPA0 choose it.
- **Tape.** The 8253/8275/CRTC DMA is disabled by the monitor's tape routines (`E008h` mode write) and
  restored afterwards. The RK waveform format is converted to 3.5 MHz T-states; the deck scales to
  the CPU clock. Loader acceleration only acts in the monitor's tape byte routine (`FBBF`/`FBDD` on
  Radio-86RK/16K/Apogey, `FC32`/`FC56` on Mikrosha) and adjusts the loop counters and stack pointer
  as the skipped instructions would have, advancing the tape by their cycle time, so the decoded
  bytes are identical. `O` records the monitor's output bit stream via `TapeDeck::record_level` and
  `written()` exports CSW.

## 4. References and licences

- **superzazu's 8080** (`github.com/superzazu/8080`, MIT, Copyright (c) 2018 Nicolas Allemand): the
  opcode semantics, T-state table and undocumented opcodes. Ported in `src/devices/cpu/i8080`;
  licence `licenses/superzazu-8080-MIT.txt`, notice row in `THIRD-PARTY-NOTICES.md`.
- **MAME** (BSD-3-Clause): `src/mame/ussr/radio86.cpp`, `radio86.h`, `radio86_m.cpp`, `mikrosha.cpp`,
  `apogee.cpp` (Miodrag Milanovic) for the machine wiring, memory maps, reset shadow, keyboard
  matrices and display callbacks; `src/devices/video/i8275.cpp/.h` (Curt Coder, AJR) for the 8275;
  `src/devices/machine/i8257.cpp/.h` (Curt Coder, Carl) for the 8257; `src/lib/formats/rk_cas.cpp/.h`
  (Miodrag Milanovic) for the RK waveform. Licence text in
  `licenses/MAME-radio86-BSD-3-Clause.txt`; notice rows in `THIRD-PARTY-NOTICES.md`.
- The local firmware and TOSEC/MAME software lists supplied the monitor strings, BASIC and test tapes.

## 5. Firmware

Local only under `tests/data/local/firmware/radio86rk/` (`<MAME set>_<file>`), never committed. The
core declares each file with its SHA-1 and size.

| Firmware id | MAME set / file | SHA-1 | Size |
|---|---|---|---|
| `radio86rk.bios` | `radio86_bios.rom` (bios.rom) | `8f3d472203e550e9854dd79e1f44628635581ed0` | 2048 |
| `radio86rk.bios16` | `radio86_radio16_rk86.16k` (rk86.16k) | `90d6af571049a7c8748eac03541e921eac3f70c5` | 2048 |
| `radio86rk.chargen` | `radio86_radio86.fnt` (radio86.fnt) | `8652787603bee9b4da204745e3b2aa07a4783dfc` | 1024 |
| `mikrosha.bios` | `radio86_mikrosha_mikrosha.rom` (mikrosha.rom) | `94b1baad0a419145939a891ff51f4324e8e4ddd2` | 2048 |
| `mikrosha.chargen` | `radio86_m86rk_mikrosha.fnt` (mikrosha.fnt) | `b5bf9abc0fff75b1aba709a7f08b23d4a89bb04b` | 2048 |
| `apogee.bios` | `radio86_apogee_apogee.rom` (apogee.rom) | `6a868371c7980f92c2fc9ced921517209f197375` | 4096 |
| `apogee.chargen` | `radio86_apogee_apogee.fnt` (apogee.fnt) | `82c5aca63ada5e4533eb0516384aaa7b77a1f8e2` | 2048 |

## 6. Controls

All keyboard keys are named by their Latin legend (`Key A`..`Key Z`, `Key 0`..`Key 9`, `Key Enter`,
`Key Space`, `Key Backspace` as `Key Back`, `Key Tab`, `Key Esc`, `Key F1`..`Key F5`, arrows, `Key
Colon` (`:`/`*`), `Key Semicolon` (`;`/`+`), `Key Comma`, `Key Period`, `Key Slash`, `Key Minus`,
`Key At`, `Key LeftBracket`, `Key Backslash`, `Key RightBracket`, `Key Caret`/`Key Tilde`, and the
modifiers `Key Shift`, `Key Ctrl`, `Key Rus/Lat`). The on-screen keyboard follows the machine's rows
with the Cyrillic JCUKEN legends printed at the top right of the Latin keys. `default_bindings()` maps
them to the PC keyboard (Shift+`;` gives the machine's shifted `*` on the `:` key).

Tape controls: Play Tape, Stop Tape, Rewind Tape, Next Tape Block, Prev Tape Block, Record Tape.
Power: Reset and Power. (The Radio-86RK has no joystick port wired in these models.)

## 7. Settings

Sync settings:
- `model`: `Radio-86RK` (default, 32K), `Radio-86RK 16K`, `Mikrosha`, `Apogey BK-01`.
- `accelerate`: accelerate cassette loading (default on); off loads in real time. It changes
  emulation timing but not the loaded memory.

Cosmetic settings: none.

## 8. Media

One `tape` slot taking `.rk`, `.rkr`, `.rka`, `.rku`, `.rks`, `.rko`, `.rkp`, `.rkm`, `.rk8`, `.gam`,
`.g16`, `.pki`, `.wav` and `.csw`. The monitor's `I` command loads a program from the tape (starting
the deck with Play Tape, as on the real machine); `O` saves one. Recorded tapes are written back as
CSW through `MediaBay::written`.

## 9. Tests and results

- `src/devices/cpu/i8080/tests/i8080_tests.cpp` (`[i8080]`): the four superzazu exercisers (local
  `tests/data/local/radio86rk/cpu_tests/`; 8080EXM hidden as `[.slow]` because it runs 2.9 billion
  instructions), cycle/flag/interrupt/HLD tests, disassembler and state. Results: all pass; TST8080
  4924 cycles, CPUTEST 255,653,383, 8080PRE 7,817 and 8080EXM 23,803,381,171.
- `src/devices/video/i8275/tests/i8275_tests.cpp` (`[i8275]`): registers/commands/geometry,
  row-buffer DMA/drawing/cursor/status/IRQ, state round-trip. Pass.
- `src/devices/io/i8257/tests/i8257_tests.cpp` (`[i8257]`): registers and reverse mode, channel 2
  memory-to-I/O with HRQ/HLDA and TC, write transfer, state round-trip. Pass.
- `src/devices/storage/tape/formats/rk_cas/tests/rk_cas_tests.cpp` (`[rk_cas]`): RK header/sync/MSB
  half-bits, GAM without sync, RKM/RK8 sample widths, empty image rejected. Pass.
- `src/cores/radio86rk/tests/radio86rk_tests.cpp` (`[radio86rk]`): all four models boot to their
  monitor prompt (local firmware); the monitor answers a typed `D` command; BASIC loaded from each
  model's local tape answers `PRINT 6*7` with 42; media accepts RK/RKM/RKA/GAM/CSW/WAV;
  accelerated and real-time loads of the same tape give the same memory; an `O` recording loads back
  through `I`; audio frame count and Apogey speaker output; debug services and hooks; state
  round-trip/determinism. Pass.
- GUI/CLI checks: 600-frame `vitrine-cli run --dump ...` gives 575,856 samples at 48 kHz =
  11.997 s (the exact 600 / 50.0125 Hz frame time); PNG frames of all four models were inspected
  (prompt, border and font, including the Apogey's highlighted title).

## 10. Open items

1. The MAME variants Radio-86RK 4K, Spektr-001, MS7007, Mikron-2, KR-03 and Impuls-03 are not
   implemented.
2. The shared 8275 does not model the 8276's differences or double-spaced rows.
3. The Mikrosha's cartridge/ROM-disk port (PPI2) is not exposed as a MediaBay slot.
4. The CPU is instruction-stepped with the superzazu T-state counts; HOLD/DMA freezes it between
   instructions, not mid-instruction, which is invisible in normal operation but a cycle-exact
   mid-instruction bus trace would differ slightly.
5. The 8275 interrupt line is modelled on the device but not wired to the 8080, as in MAME's
   Radio-86RK; the Radio-86RK's monitor polls the status register.

6. The Apogey BK-01Ts, the colour model (Emu80: red, green and blue from GPA0, GPA1 and highlight), isn't a model yet.

## 11. Decisions

- **Maker "Radio magazine"**: the Radio-86RK was published in Radio magazine (1986) and MAME's maker
  is unknown; the launcher groups the family under Radio magazine.
- **Instruction-level 8080, T-state counts**: superzazu's CPU model is kept as its tests pin its
  exact cycle behaviour; 8275/DMA events are serviced at instruction boundaries and the DMA holds the
  CPU until its transfer finishes.
- **Frame length 319,920 master ticks (50.0125 Hz)**: the exact 16 MHz / 2 pixel clock, 516 x 310
  raster; the active 468 x 300 display is the picture, shown 4:3, with the monitor's border.
- **Loader acceleration by loop pass**, not by bypassing the ROM: the monitor's own decoder still
  reads every transition from the signal; only the waiting passes are folded and the tape moved.
- **Recording writes CSW**: the shared tape writer; the Radio-86RK `O` command's bit stream is
  recorded from port C bit 0.

## 12. The Partner 01.01

The Partner 01.01 (1987) has 64K of RAM, a monitor, an assembler and BASIC in ROM, and slots for modules. It is a class of its
own, `src/cores/radio86rk/partner.cpp`, built from `src/cores/shared`; the other models' code is unchanged.

**Status:** since 2026-12-24 the monitor, BASIC in ROM and tapes run: Exolon, Night Rally and Press in colour, Pac-Man, Digger,
Клад and Пасьянс. CP/M 2.2 starts from a disk (`E2`) and lists it. Nothing below has been
checked against a real machine.

- **Clocks.** The 8080 and the colour board's 8253 run at 2 MHz, the 8275 and the 8257 at 1.5 MHz. A frame ends as the 8275's
  vertical retrace begins, so its length follows what the program sets: 49.4 Hz from the monitor (98 characters by 310
  lines), 50.1 Hz from the colour board's ROM (96 by 312). `refresh_rate()` follows it.
- **Memory.** Bits 4 to 7 of &DA00 choose one of the address PROM's maps. "Module ROM" and "module RAM" are the windows of
  the module chosen at &DE00.

| Map | What the CPU sees, each range up to the next |
|---|---|
| 0 | 0000 ROM 2, 0800 RAM 1, 8000 RAM 2, D800 ports, E000 module ROM, E800 ROM 2 |
| 1 | 0000 RAM 1, 8000 RAM 2, D800 ports, E000 ROM 2 |
| 2 | 0000 RAM 1, 8000 RAM 2, D800 ports, E000 module ROM, E800 ROM 2 |
| 3 | 0000 RAM 1, 8000 RAM 2, D800 ports, E000 module ROM |
| 4 | 0000 RAM 1, 8000 RAM 2, B800 module RAM, C000 RAM 2, D800 ports, E000 module ROM |
| 5 | 0000 RAM 1, 8000 module RAM, C000 RAM 2, D800 ports, E000 module ROM |
| 6 | 0000 RAM 1, 8000 RAM 2, A000 ROM 1, C000 RAM 2, D800 ports, E000 module ROM, E800 ROM 2 |
| 7 | 0000 RAM 2, 8000 RAM 1, D800 ports, E000 module ROM, E800 ROM 2 |
| 8 | 0000 RAM 1, 8000 module ROM, A000 ROM 1, C000 ROM 2, C800 module RAM, D800 ports, E000 module ROM, E800 ROM 2 |
| 9 | 0000 RAM 1, 8000 module ROM, A000 RAM 2, C800 module RAM, D800 ports, E000 module ROM, E800 RAM 2 |
| 10 | 0000 RAM 1, 4000 module ROM, 6000 RAM 1, 8000 module RAM, C000 ROM 2, C800 RAM 2, D800 ports, E000 module ROM, E800 ROM 2 |
| 11 to 13 | nothing |
| 14 | 0000 RAM 2, 7800 module RAM, B800 module ROM, D800 ports, E000 ROM 2 |
| 15 | 0000 RAM 2, 8000 RAM 1, F800 ROM 2 |

- **Ports.** &D800 8275, &D900 8255 (the Radio-86RK's keyboard, with the shifts a bit lower and the tape on bit 7), &DA00 the
  map, &DB00 8257, &DC00 to &DDFF the module's own, &DE00 the module, by its lowest low bit: 1 the disks, 2 the colour board.
- **8257.** Channel 0 moves the disks' bytes, 2 the picture's, and 3 refreshes the RAM every 18 CPU clocks.
- **Interrupt.** The 8275's vertical retrace gives RST 6.
- **Disks** (sync setting `disks`). A WD1793 at &DC00 with two drives of 80 tracks, two sides and five sectors of 1024 bytes;
  &DD00 bit 3 is the drive and bit 7 the side. The boot program reads 128 bytes of a sector and expects Lost Data, so the
  sectors' bytes come at the disk's speed.
- **Colour board, the MCPG** (sync setting `colour_board`). 4K of RAM holds two sets of 128 characters, four wide dots by
  eight lines in eight colours. The 8275's attributes give the background, and one of them shows the machine's own picture
  through. Its 8253 has three voices.
- **Sound.** The beeper is bit 2 of the 8275's line counter, gated by port C bit 1.
- **Loading.** A tape: `I`, start the tape, then `G` and the program's first address. BASIC: `B`. A disk: `E2` starts CP/M.
- **Media.** Tapes as `.rkp`; disks as `.cpm`, the 819,200 bytes of the sectors in order, side by side.
- **Not built:** the later SD card, and MAME's variants of the machine with other graphics boards.
- **References:** Emu80 (GPL-3.0-or-later) for the PROM's maps, the modules' ports and the colour board; MAME's `partner.cpp`
  (BSD-3-Clause) for the ROMs and the wiring; the machine's own ROMs.
- **Tests:** `src/cores/radio86rk/tests/partner_tests.cpp` (`[partner]`), with local media in `tests/data/local/radio86rk/partner`.
