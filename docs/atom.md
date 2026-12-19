<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Acorn Atom core

**Status (2026-12-13): built, boots every model, and plays its media.** The Atom in 2K, 5K and 12K,
with and without the floating-point ROM and with the Acorn disk pack (8271 + DOS), boots to BASIC,
answers typing through the default bindings, shows the MC6847's text, semigraphics and graphics modes
through the 8255, plays its speaker, loads `.atm` programs at once, mounts 40-track single-sided DOS
disks, and plays `.uef`, `.csw` and `.wav` tapes as a signal through the ROM's own loader, with loader
acceleration (on by default): Tangled's INDEX loads through `*LOAD"INDEX"` in 270 frames instead of 1660, with the
same memory (a test). Replays deterministically from savestates.

## The machines

| `model` | RAM | Floating point | Disk pack |
|---|---|---|---|
| `Atom12` (default) | 12K | yes | no |
| `Atom12NoFP` | 12K | no | no |
| `Atom5` | 5K | yes | no |
| `Atom5NoFP` | 5K | no | no |
| `Atom2` | 2K | yes | no |
| `Atom2NoFP` | 2K | no | no |
| `AtomDisk` | 12K | yes | yes |

The RAM is split as the real machine decodes it: 1K at `&0000-&03FF`; text RAM at `&2800` (5K on a
12K Atom, 3K on the 5K one, none on the 2K one); video RAM at `&8000` (6K on a 12K Atom, 1K otherwise).
A 2K Atom keeps its BASIC program in the upper half of its 1K of video RAM (`$12 = &82`), which is what
the ROM itself does when `&2901` reads back as no RAM. The disk pack adds `&2000-&27FF` of RAM for the
DOS buffers and the 8271 at `&0A00-&0A07`.

## The hardware as emulated

- **6502** at 1 MHz (4 MHz crystal / 4), the shared cycle-stepped NMOS core.
- **The clock.** The master time is the MC6847's own: 14.31818 MHz ticks, 912 a line, 262 lines a field
  (59.92 Hz). A 6502 cycle is 14 or 15 of them (a running division, so the 1 MHz average is exact).
  `refresh_rate()` is `14318180/238944`.
- **MC6847.** Driven by 8255 port A: bits 0-3 the keyboard column, bit 4 A/G, bits 5-7 GM0-GM2; port C
  bit 3 CSS. The shared XRoar-derived VDG draws the 32-column text and semigraphics modes and the
  colour/monochrome graphics modes up to 256x192. The host supplies the video RAM with the Atom's
  addressing (text rows repeat a 32-byte row for 12 scanlines; 32- and 16-byte-per-line graphics modes
  advance per line) and the attribute lines: D6 is A/S *and* INT/EXT, D7 is INV (as MAME's Atom driver
  wires them). FS comes back on port C bit 7 and ends the frame.
- **8255 (PPI).** Port A output (keyboard column + VDG mode), port B input (six keyboard rows plus CTRL
  and SHIFT, active low), port C lower output (cassette out, speaker, CSS) and upper input (2400 Hz
  reference, cassette in, REPT, FS). The control word the ROM writes at reset (`&8A`) is honoured.
- **The 2400 Hz reference** is a 2403.846 Hz square wave (4 MHz / 16 / 13 / 8, MAME's clock device), so it
  toggles twice a cycle; the ROM waits on it and samples the cassette input on PC5. Until 2026-12-19 it toggled
  once a cycle, a 1202 Hz square: real tapes still loaded (the loader times PC5's edges), but the save routine,
  which gates its output with the reference, wrote tones an octave low that nothing could read back.
- **Sound.** The speaker (port C bit 2) through `StereoSynth` at `kAudioSampleRate`.
- **Optional 6522** at `&B800` (16 registers mirrored to `&BFFF`), clocked at 1 MHz; no printer is wired.
- **Disk pack.** An Intel 8271 (the shared beebjit-derived model) at `&0A00-&0A07` with two 5.25",
  40-track single-sided drives; its NMI goes to the CPU. FM, ten 256-byte sectors a track.
- **Colour.** The Atom was sold for a black-and-white TV: by default the VDG's twelve colours are shown
  as their luminance in greys (green reads light grey). The `colour_card` sync setting switches to the
  VDG's colours.
- **No motor line.** The Atom has no cassette relay, so a tape plays when the recorder's PLAY is pressed
  (the "Play Tape" control); inserting a tape starts it, so `*LOAD` can be typed first and the tape
  inserted at "PLAY TAPE".

## Firmware

Local only (`tests/data/local/firmware/atom/`), never committed. The core declares each by SHA-1.

| id | file | size | SHA-1 |
|---|---|---|---|
| `atom.abasic` | `atom_abasic.ic20` | 8192 | `0072c83458a9690a3ea1f6094f0f38cf8e96a445` |
| `atom.afloat` | `atom_afloat.ic21` | 4096 | `ebcde5b36cb3a3344567cbba4c7b9fde015f4802` |
| `atom.dosrom` | `atom_dosrom.u15` | 4096 | `71ea0a4b8d9c3caf9718fc7cc279f4306a23b39c` |

`atom.abasic` is required; the floating-point and DOS ROMs are resolved when a model uses them. The
DOS ROM's dump here differs from MAME's list by SHA-1 (the image in the local set is used).

## Controls

The full matrix as named keys with the Atom's own legends: `Key ESC`, the digits and letters,
`Key Minus` (`-`/`=`), `Key Comma` (`,`/`<`), `Key SemiColon` (`;`/`+`), `Key Colon` (`:`/`*`),
`Key RightBracket`, `Key Backslash`, `Key At`, `Key LeftBracket`, `Key Slash` (`/`/`?`),
`Key Period` (`.`/`>`), `Key Caret` (the moulded up arrow), `Key CursorUpDown` and
`Key CursorLeftRight` (the two cursor keys), `Key SPACE`, `Key RETURN`, `Key COPY`, `Key DELETE`,
`Key LOCK`, `Key CTRL`, `Key SHIFT`, `Key REPT`, `Key BREAK`; `Power`. The cassette's own buttons are
`Play Tape`, `Stop Tape`, `Rewind Tape`, `Next Tape Block`, `Prev Tape Block` and `Record Tape`.

`default_bindings()` puts the keyboard on a PC keyboard (CTRL on Left Ctrl, REPT on Right Ctrl,
DELETE on Backspace, COPY on Tab, LOCK on Caps Lock, BREAK on Insert, `:` on the apostrophe key,
the cursor keys on the PC's arrows). The on-screen keyboard is the `.osk.atom` shape.

## Settings

- Sync: `model`, `colour_card` (off: greys, on: colour), `accelerate_loaders` (on): the kernel's tape byte routine
  at &FBEE run outside the CPU. It waits for the start bit (eight long half-cycles, each timed by counting passes of
  a loop until port C bit 5 changes), then counts the input's changes over 83 passes for each of eight bits (12 or
  more: a 1). The accelerator runs those instructions with each one's cycles, reading port C on the same cycle of
  each LDA and LDY as the CPU would, winds the tape on by those cycles, and leaves memory (&EC, &C3, &C0, &C4, &C5,
  the checksum at &DC, the stack byte), the registers and the flags as the routine leaves them, then takes its RTS;
  the machine's clock doesn't move. Only where the kernel's bytes are the routine's; a tape that ends hands the
  routine back to the CPU. (Added by the main session, 2026-12-13.)
- Cosmetic: `volume`.

## Media

- **Tape** (`.uef`, `.csw`, `.wav`): the shared tape deck, the blocks' FSK signal sampled on PC5 with
  the 2400 Hz reference on PC4, through the ROM's loader (`*LOAD`). `.uef` at 300 baud (`&0117`) is
  handled by the shared reader.
- **Program** (`.atm`, and the Wouter Ras `.tap` files that are the same header): quick loaded exactly as
  MAME's Atom does — `name[16]`, start, run, size, data; a BASIC program (`run = &C2B2`) sets the
  end-of-program pointer at `&0C/&0D`, a machine-code one jumps to its run address. The sync setting
  `autorun` (on by default) types `RUN` and Return for BASIC programs.
- **Disk** (`drive_0`, `drive_1`): `.ssd` and the Atom's `.dsk` (a raw 40-track, single-sided,
  10 x 256-byte FM dump) through the 8271; the disk pack's DOS ROM is required. Write-back is the raw
  `.dsk` (or an SSD).
- **Recording** a tape writes a CSW, as the other cores do: the output is MAME's `PC0 && !(PC1 && !2400 Hz)`,
  sampled at each change of the port and of the reference. A BASIC `SAVE` loads back on a fresh machine (test).

## Tests and results

`src/cores/atom/tests/atom_tests.cpp`, tag `[atom]` (the UEF loader test is `[.slow]`):

- every model boots to BASIC (`ACORN ATOM` and `>`), all 7;
- BASIC takes `PRINT6*7` through the default bindings on 12K, 5K and 2K and prints `42`;
- deterministic replay from a savestate for 12K and the disk pack;
- the field is 262 x 912 ticks (59.92 Hz);
- the debugger services (registers, exec hook, memory domains, reset vector `&FF3F`);
- the media slots take a UEF, CSW, WAV, a `.dsk` disk and an ATM program, and the tape plays;
- the ROM's own byte reader runs on the UEF signal (`[.slow]`);
- `10 PRINT 42` saved with `SAVE"T"` onto a blank tape loads with `LOAD"T"` on a fresh machine and `RUN` prints 42
  (`[.slow]`, 67 s in a debug build).

All pass locally: `[atom]` runs 8 test cases and 104 assertions (the seven non-hidden ones are
registered with CTest; the `.slow` loader test is run directly). The `[osk]`, `[allcores]`,
`[firmware]` and `[debugger]` suites also pass with the core registered, and
`vitrine-cli verify-determinism --core atom` passes for 12K and the disk pack.

## References and licences

- MAME's `atom.cpp` (BSD-3-Clause) — the memory map, the 8255 wiring, the keyboard matrix, the `.atm`
  header and the 8271/DOS placement. Used as a reference; no MAME code was copied.
- The shared devices carry their own notices: the 6502 (floooh/chips, zlib), the MC6847 (XRoar,
  GPL-3.0-or-later), the 8255 (Vitrine), the 6522 (b2, GPL-3.0), the 8271 (beebjit, GPL-3.0), the
  tape deck (BizHawk, MIT/GPL-3.0) and UEF reader (beebjit, GPL-3.0), `StereoSynth` (BizHawk).

## Open items

1. **The leader wait** (the kernel's loop at &FB8E, which counts a block's leader tone) still runs on the CPU at tape
   speed; only the byte routine is accelerated. Accelerating the leader the same way would cut the time between
   blocks too.
2. **The test once typed `*LOAD` without a name**, which takes the kernel's nameless path (skipping named blocks),
   so nothing loaded; a named load (`*LOAD"INDEX"`) is now the test, and it loads.

3. **The disk pack's DOS** boots and the 8271 reads the images, but a full `*DOS`/`*CAT` session was not
   run in the tests (the media, geometry and catalogue report are checked).
4. **The 6522** is instantiated and clocked but has no printer or other peripheral wired.
5. **Colour card palette** is the VDG's nominal colours; a measured Atom Colour Card palette would be
   better.

## Decisions

- The master clock is the VDG's 14.31818 MHz tick with the 6502 at 1 MHz derived by an exact running
  division; this keeps the VDG's own event constants and the real NTSC field length.
- RAM sizes map to the real decoding: 2K = 1K lower + 1K video; 5K = 1K lower + 3K text + 1K video;
  12K = 1K lower + 5K text + 6K video, matching MAME's "text 5K / video 6K" default and the ROM's
  `&2901` test.
- `model` carries the floating-point ROM choice (explicit no-FP variants) as the brief asks; firmware is
  requested only for the model chosen.
- The `.dsk` extension is the Atom's raw FM 40-track dump, loaded with the Acorn SSD geometry
  (10 x 256, FM) and written back in the same layout.
- A tape starts when inserted (the Atom has no motor relay); "Play Tape" also starts it. This keeps
  `*LOAD`, which first prints "PLAY TAPE" and waits for a key, workable.
- Loader acceleration runs the kernel's byte routine outside the CPU (the Dragon's approach), not a faster tape.
