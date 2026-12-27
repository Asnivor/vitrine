# The EACA Colour Genie EG2000 core

**Status: working.** Both models boot to BASIC (the European ROM's 40 x 25 screen, the New Zealand
ROM's 40 x 24), answer a typed `PRINT 6*7` with 42, show the start-up screen and a loaded game's
title through the CRT monitor, play the AY-3-8910, load TOSEC tapes with `CLOAD` and `SYSTEM`
(accelerated by default) and carry the EG2013 disk controller. The disk controller reads the local TOSEC `.cgd` and `.td0` images: the DOS lists a disk's files
with `CMD "I"`, loads and runs a BASIC game from a `.cgd` disk (*JUMP!* on BAS-Voll) and runs a
program from a `.td0` disk (*Sound Editor* on Utilities).

The core is in `src/cores/cgenie/`: `cgenie.cpp` is the machine, `video.cpp` the display,
`keyboard.cpp` the matrix and on-screen keyboard, `tape.cpp` MAME's `.cas`, `disk.cpp` the EG2013.
Tests are in `src/cores/cgenie/tests/cgenie_tests.cpp` (tag `[cgenie]`).

## The machines

| Model | ROM | Text | Palette |
|---|---|---|---|
| Colour Genie EG2000 (`cgenie`, the default) | four 4K BASIC ROMs at &0000-&3FFF | 40 x 25 (R6 = 25) | the European palette |
| Colour Genie EG2000 (New Zealand) (`cgenienz`) | `cg-basic-rom-v1-pal-en.rom` (version 1) or `cgromv2.rom` (version 2, the `nz_rom` setting) | 40 x 24 (v1) or 40 x 25 (v2) | the New Zealand palette |

RAM is 16K as shipped or 32K (`ram`). Both models take the EG2013 disk controller and its two
5.25" drives. The character ROM is the default set `cgenie1.fnt`; MAME also loads `cgenieg.fnt` (the
German set with umlauts) over it at the same address, so the default set is the ideal dump and the
German one an acceptable substitute.

## Hardware as emulated

- **CPU:** Z80 at 17.73447 MHz / 8 = 2,216,808.75 Hz, with the video wait states (see Decisions).
- **Memory:** 16K of ROM at &0000; RAM from &4000 (16K or 32K); the 1K colour RAM at &F000
  (reads OR &F0, writes keep the low nibble); the 1K font RAM at &F400; the keyboard at &F800-&FBFF
  (a row select in the address's low byte, a pressed key reading 1); the cartridge space at
  &C000-&EFFF and &FC00-&FFFF (nothing fitted); with the EG2013, its 8K DOS ROM at &C000-&DFFF.
- **I/O:** &F8 the AY's register select, &F9 its data (the AY's port A is the parallel/joystick port
  and port B is read for the sticks and keypads); &FA/&FB the HD6845S's address and data; &FF the
  control port: bit 0 the cassette output, bit 1 the serial output, bit 2 the background colour
  select, bits 3-4 the character ROM/font RAM range selection, bit 5 the 160 x 96 graphics mode.
  Reading &FF gives the cassette input in bit 0 and the idle serial RX/DCD in bits 1-2.
- **Video:** the HD6845S at 17.73447/16 = 1,108,404.375 Hz drives the display; the screen is 568 dots
  by 312 lines at 8,867,235 Hz (17.73447/2), i.e. 71 characters of 8 dots a line and 39 character rows
  of 8 lines (142 T-states a line, 44,304 a frame, 50.036 Hz). The display's registers R0-R15 come
  from the ROM's table at RAM &42F0 (text) or &4300 (graphics), written by its own routine (found at
  ROM &3870). The 40 x R6 display is centred in the middle 384 x 256 dots, with the background colour
  as the border. Text: 8 x 8 cells from the character ROM (codes below 128, or the two ranges the
  control port's bits 3-4 select) or the 1K font RAM, with the cell's ink from the colour RAM. The
  cursor is the 6845's cursor output (R10/R11's scanlines, blinking as R10 bits 5-6 say). Graphics:
  each byte is four 2-bit pixels (160 across), each two dots wide and repeated on the character row's
  two scanlines, the four values mapped to {background, palette 8, palette 6, palette 5} as MAME does.
- **Colours:** MAME's measured 16-colour palettes for Europe and New Zealand; the background is one
  of five colours (black, dark orange, dark green, dark grey, dark purple) from the control port.
- **Sound:** the AY-3-8910 at 2.2168 MHz through `StereoSynth`; the cassette output is mixed in at a
  low level, as MAME routes it (0.05 against the AY's 0.75).
- **Cassette:** `.cas` (MAME's format, corrected), WAV and CSW through the shared tape framework,
  with Play/Stop/RTZ/Next/Prev/Record. Auto-play starts the tape at the ROM's first cassette poll.
- **Disks:** the EG2013 with an 8K DOS ROM at &C000 and a WD2793 at &FFE0-&FFEF (the low nibble:
  &x0 the interrupt latch and drive/side select, &xC status/command, &xD track, &xE sector, &xF
  data); a 25 ms timer interrupt (latch bit 7) and the FDC's INTRQ (bit 6); two 5.25" drives.
- **Monitor:** a colour TV through `CrtMonitor`'s TV profile: 4:3, the picture's 384 x 256 dots
  with the PAL overscan, the line sync at the start of the line and the field sync at the frame's
  start.

## Firmware

| id | File | SHA-1 | Bytes |
|---|---|---|---|
| `cgenie.rom1` | `cgenie_cg_rom1.z1` | `fe7f06f8e2b648d695d4787d00a374d3e4ac5d39` | 4096 |
| `cgenie.rom2` | `cgenie_cg_rom2.z2` | `343d595b4eeaea627f9c36d5cef3827c79593425` | 4096 |
| `cgenie.rom3` | `cgenie_cg_rom3.z3` | `6ba151759fd8fd367806cf2dd5f1dfc33ee9521f` | 4096 |
| `cgenie.rom4` | `cgenie_cg_rom4.z4` | `d7d61208a9855ffd09ecb051618f5ed6a8816f3f` | 4096 |
| `cgenie.font` | `cgenie_cgenie1.fnt` (ideal), `cgenie_cgenieg.fnt` (German, acceptable) | `d53df8212b521892cc56be690db0bb474627d2ff` / `fb96f608fdb47391145fdcd614a9c7a79756e6a4` | 2048 |
| `cgenienz.rom1` | `cgenienz_cg-basic-rom-v1-pal-en.rom` | `b7f984bc5cd979c7ad11ff909e8134f694aea7aa` | 16384 |
| `cgenienz.rom2` | `cgenienz_cgromv2.rom` | `e199e4429bab6f9fca2bb05e71324538928a693a` | 16384 |
| `cgenie.fdc` | `cgenie_fdc_cgdos.rom` (ideal), `cgenie_fdc_cgdos-v2.rom` (acceptable) | `6dcac110f87897e1ee7521aefbb3d77a14815893` / `513fef9fea81bee8f5edcf831095e90941e7cd69` | 8192 |

The local dumps are the MAME sets `cgenie.zip`, `cgenienz.zip` and `cgenie_fdc.zip` renamed. The
firmware is local only; the core declares it and the host's firmware manager resolves it. The DOS
ROM's other dump (`cgenie_fdc_cgdos_a.c` + `.d`) is MAME's second BIOS; this core declares the
16K dumps only.

## Controls

- **Keyboard:** every key as a button with the machine's legend: `Key A`-`Key Z`, `Key 0`-`Key 9`,
  `Key @`, `Key Colon`, `Key Semicolon`, `Key Comma`, `Key Minus`, `Key Period`, `Key Slash`,
  `Key Return`, `Key Space`, `Key Shift`, `Key Ctrl`, `Key Break`, `Key Clear`, `Key Up`,
  `Key Down`, `Key Left`, `Key Right`, `Key Mod Sel`, `Key Rpt`, `Key F1`-`Key F4`, `Key L.P.`.
  The on-screen keyboard (`.osk.cgenie`) has the machine's six rows.
- **Joysticks** (`joysticks`): `P1 Up/Down/Left/Right/Fire`, `P1 Keypad 0`-`9`, `*`, `#`, and `P2...`.
  They are read through the AY's ports, as the BASIC ROM's `JOY` and `KEYPAD` routines (3A5E, 3A87) do:
  port A (register 14) writes the 6-bit compare value, whose bits also select the keypads' columns
  (low; bits 0-2 the first pad's, 3-5 the second's), and port B (register 15) reads the four rows
  (bits 0-3, low when pressed) and four comparators (bits 4-7). Fire presses the keypad's 0, which
  *Galactic Attack* fires with; *Lunar Lander* takes any key.
- **Tape:** Play Tape, Stop Tape, RTZ Tape, Next Tape Block, Prev Tape Block, Record Tape.
- **Power:** Reset, Power.

`default_bindings()` maps the PC keyboard to the letters, digits and punctuation, Return, Home
(CLEAR), Escape (BREAK), the arrows, Shift, Ctrl, Alt (MOD SEL), Page Down (RPT), Space, and the
game pads' sticks and buttons. F1-F4 are left for the host's hotkeys (as MSX does); they are on the
on-screen keyboard and can be remapped.

## Settings

Sync (they change emulation): `model`, `ram` (16K/32K), `nz_rom` (v1/v2), `joysticks`,
`disk_controller`, `disk_drives` (1/2), `accelerate_loaders` (on), `auto_tape` (on), `wait_states`
(on). Cosmetic: `volume`.

## Media

Tapes: `.cas`, `.wav`, `.csw`. `.cas` is handled by the core (`tape.cpp`); WAV/CSW go through
`devices::read_tape`. Disks: `.dsk`/`.img`, `.cgd` and `.td0`. A `.cgd` is read by the core
(`disk.cpp`): its 80-byte header gives the geometry (tracks, sides, 18 sectors of 256 bytes), four
more reserved sectors follow, then the sectors track by track (cylinder by cylinder, side 0 then
side 1) as 36-track/18-sector MFM in the Colour Genie's sector-ID order, with the directory track's
deleted data mark. A `.td0` is handled by the shared TD0 reader in `devices::load_disk_image`. An
extended DSK goes through the shared reader; a raw image is taken as 40 tracks, one side, 9 x 512
bytes (or 16 x 256 for a 160K image). A written disk comes back as an extended DSK.

## Tests and results

`vitrine_tests.exe "[cgenie]"` — **15 test cases, 7,143 assertions, all pass** (MSVC debug,
2026-12-14):

- every model (both European and New Zealand, and NZ v2 with 32K) boots to READY (local firmware)
  and answers a typed `PRINT 6*7` with 42;
- the frame rate is 50.036 Hz;
- the start-up screen is green text on black in a border (checked in the framebuffer), and the
  control port's background colour fills the picture;
- a 120-frame run is deterministic, a savestate at 60 replays it exactly;
- savestates round-trip on both models with joysticks and the disk controller;
- every matrix key is a button and every on-screen key exists; the joystick names are present;
- the AY makes a sound (a test program writes its registers and the audio peaks);
- `CLOAD` loads a BASIC tape (`Bumm Bumm`) accelerated and in real time, and the two leaves the same
  program memory; `LIST` shows its lines;
- a BASIC `CSAVE"T"` recording from a blank CSW loads back as `CLOAD"T"` on a fresh Colour Genie and `RUN` prints `42`.
- `SYSTEM` loads `Colour Kong`, which draws its title screen ("Colour Kong", "(c)1983 TCS");
- with the EG2013 fitted the machine boots the DOS ROM's own DISK-BASIC ("FILES ?"), and the chip
  answers at chip level (restore gives Track 0, not busy; the 25 ms timer latch raises and reading
  clears it);
- the EG2013 lists a real `.cgd` disk (BAS-Voll, 32K): `CMD "I"` shows its catalogue, and
  `RUN "JUMP/BAS"` loads and runs the game's title/instruction screen;
- the EG2013 lists a real `.td0` disk (Utilities): `CMD "I"` shows its catalogue and
  `RUN "SOUND"` loads and runs the Sound Editor;
- the `.cas` reader accepts the three image forms.

The `[debugger][allcores]` test passes (1,316 assertions), and the full CTest suite before the last
test-only edits passed **1,264 of 1,264** (55 minutes, `ctest -j 3`); the final binary's Colour Genie
and Debugger cases were rerun through CTest (21 of 21).

Pictures looked at (the dumped PNGs, 424 x 265 with a 4:3 virtual size): the start-up's green
"MEM SIZE?" / "COLOUR BASIC" / "READY" on black inside the border; *Colour Kong*'s title screen
("Colour Kong", "(c)1983 TCS", "16k - Version", "von Harald Boegeholz", "Bitte druecken Sie <S>")
centred; *Bumm Bumm*, a BASIC game, after `CLOAD`/`RUN` and the players' names, in its 160 x 96
graphics mode (a blue terrain on black); and *JUMP!* loaded from the BAS-Voll `.cgd` disk, showing a
magenta "JUMP!" title with "by Steffen Gehring", the player sprite and the instructions on black
("This is you =>", "@" objects, snakes, "PRESS <RETURN>") — the disk read, BASIC load and both text
and graphics display in one picture. The sound is 5.996 s for 300 frames (50.036 Hz).

## Open items

1. **Disks: real images work single-sided; double-sided `.cgd` images do not yet.** The local TOSEC
   `.cgd` (single-sided, 40/41 tracks) and `.td0` (41 tracks) disks boot, list, load and run. The
   `.cgd` reader also parses the four double-sided files (header 80/81 tracks, 2 sides), laying
   their sectors out cylinder by cylinder, but the DOS's default drive 0 parameter table is the
   18-sector single-sided 40-track format, so `CMD "I"` gives "DISK: 17 Error": whether CGDOS needs
   a different drive format or the files use another track/side layout should be checked. 
2. **The video wait states and the cassette's speed are a compromise.** MAME's TODO suggests one wait
   cycle in five; with that and the tape at MAME's 2400 samples/s the ROM's fixed delays miss the bit
   cells, so the tape is played 6/5 slower than its nominal rate when the waits are on (see
   Decisions). A real machine's cassette timing should settle which is right.
3. **The graphics mode's visible height.** The ROM's graphics table (R4 = 126, R6 = 102, R9 = 1)
   describes a 204-line display of 102 rows; the advertised resolution is 160 x 96. MAME draws a
   byte's four pixels on both scanlines of the character row, which is followed here, so the picture
   is 160 x 102 with the last rows normally off the useful area. Games that draw in graphics mode
   should be checked against photographs.
4. **The on-screen keyboard's row layout** follows two photographs (checked at review, 2026-12-14):
   F1-F4 in a column at the right, the up and down arrows before Q and A, @ and the left and right
   arrows after P, `; :` and a wide RETURN after L, MOD SEL beside the space bar. The photographs are
   too small to read the keys at the row ends, so the places of RPT, CTRL, CLEAR and BREAK are
   inferred, and two small keys at the left of the A and Z rows are left out as unknown. A sharp
   photograph or the manual's keyboard diagram should settle them.
5. **Joysticks: settled 2026-12-27.** The select value was taken from the AY's register 7 instead of
   port A, so no program could read the sticks; the second keypad's columns and the keys' order were
   wrong too. Both now follow the BASIC ROM's routines and its table at 3AE4.
6. **Not modelled:** the RS-232 port (its RX/DCD read idle), the printer/parallel port beyond the
   joystick interface (port A reads &FF), the light pen, the EG2000's cartridge space, and the exact
   `.cas` recorder (a recorded tape is written as CSW, as the shared deck does).
7. **The 6845's counters are not clocked.** The register file drives the display; the chip's own
   counter state is not used because the machine's field is the fixed 312-line PAL one (and clocking
   the shared device's engine costs a third of the frame). A game that changes R0-R9 mid-frame would
   see its new values only at the next frame.
8. **Packaging:** `win-msvc-release`, `dist/` and `build/output/` were not refreshed (the worker
   cannot rebuild the release package within the task's time).

## Decisions

- **Two models, one core.** `model` picks the ROM set and palette; `ram` and `nz_rom` are separate
  sync settings (RAM 16K/32K; the NZ BASIC v1 or v2). The per-model defaults are the schema's.
- **The frame is the PAL one:** 44,304 CPU T-states (568 x 312 dots at 8.867 MHz) = 50.036 Hz. The
  ROM's text registers give exactly 312 lines (39 rows of 8); its graphics registers give a shorter
  CRTC field, but MAME's screen is fixed at 312 lines, and a fixed frame keeps the monitor and the
  host's A/V timing stable. The display is placed in the middle 384 x 256 dots of that field.
- **Wait states on, one T-state in five** (MAME's TODO, unverified): a `wait_states` sync setting,
  default on, holds the CPU one T-state after every five. The AY and the tape run on the machine
  clock, so the sound and the cassette keep real time; the CPU executes five sixths of the cycles.
- **The tape is played 6/5 slower when the waits are on.** The ROM's cassette delays are fixed CPU
  T-state counts (the writer's 75 and the reader's 105 in RAM at &4311/&4312), which the waits stretch
  by 6/5; the tape's cells are stretched by the same ratio so the reader's samples still fall between
  the bit edges. Without waits the tape plays at MAME's nominal 2400 samples/s.
- **`.cas` encoding corrected.** MAME's `cgen_cas.cpp` emits one 2400 Hz sample for a 0 bit and two
  for a 1 (its note says the format does not work); the machine's writer emits two samples every bit,
  the second toggled for a 1. Vitrine does the latter, which the ROM's reader and `CLOAD`/`SYSTEM`
  confirm. A short lead-in of silence makes the first read start on a bit boundary.
- **The loader acceleration** follows the TRS-80 core: the ROM's poll loop at &0200 and its DJNZ
  delay at &020F are recognised by their bytes; the passes before the next edge are made at once,
  the tape moved on by their time (the wait phase and R too). The delay pass is skipped only in whole
  DJNZ counts, so the sample lands at the tape position it would have. Both CLOAD and SYSTEM load.
- **Keyboard matrix and legends** are MAME's rows and bits (active high), with the machine's own key
  names; the joysticks and keypads are the EG2013's, read through the AY's ports.
- **The display through `CrtMonitor`:** a TV profile with the machine's own sync and picture, one
  buffer row a scanline (the monitor's second row of each pair is dropped, so a PNG is square).
- **The disk controller** is the shared `Wd1772` model set to be a WD1793 (a WD2793 takes the same
  commands). It reads at the drive's own speed, and a disk's FM tracks as well as its MFM ones. &FE
  written to the command register is single density and &FF double: the DOS writes &FE with bit 0 of
  its drive table's flags, which its own table sets for 18 sectors a track and clears for 10. The
  DOS ROM is ideal as `cgdos.rom` and the typed-in v2 as an acceptable alternative.
- **`.cgd` images** are read directly in the core. The format's 80-byte header gives tracks, sides,
  18 sectors of 256 bytes; four reserved sectors precede track 0; sectors follow cylinder by
  cylinder (side 0 then side 1) in sector-ID order 0-17, with MFM tracks built with gap 3 = 21 and
  the directory track (header tracks / 2 + 1, i.e. 21 single-sided / 41 double-sided) carrying the
  deleted data mark as MAME's `cgenie_dsk.cpp` does. Trailing padding sectors after the geometry
  are ignored; `.td0` goes through the shared reader.

## References and licences

- MAME's `src/mame/misc/cgenie.cpp` (GPL-2.0-or-later, Dirk Best): the memory map, ports, keyboard
  matrix, display rules, palette and control port; `bus/cgenie/expansion/floppy.cpp` and
  `parallel/joystick.cpp` (GPL-2.0-or-later, Dirk Best); `lib/formats/cgen_cas.cpp`
  (BSD-3-Clause, Wilbert Pol); `lib/formats/cgenie_dsk.cpp` (BSD-3-Clause, Dirk Best) for the disk
  format's track geometry and deleted-mark directory track. See `THIRD-PARTY-NOTICES.md` and
  `licenses/MAME-cgenie-GPL-2.0-or-later.txt`, `licenses/MAME-cgenie-BSD-3-Clause.txt`.
- The TRS-80 core and MAME's TRS-80 driver for the loader-acceleration pattern and the Z80/CRTC/tap
  framework's use (the Colour Genie's BASIC is a Level II relative).
- Vitrine's shared devices: `cpu/z80`, `video/crtc6845` (HD6845S type 0), `video/crt_monitor`,
  `sound/ay3891x`, `sound/synth`, `storage/tape`, `storage/floppy`.
