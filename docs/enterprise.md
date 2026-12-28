<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Enterprise 64 and 128 core

**Status first (2026-12-14).** Both machines boot EXOS: the RAM test ("EXOS 2.1  TESTING", a second a 16 KB
page), the ENTERPRISE logo with "(c) 1985 Intelligent Software Ltd", and a key opens the built-in Enterprise Word
Processor, which takes typed text (tested on the 64 and the 128). The worker built the core, its media slots and
debug services; the main session took it over and replaced Nick with a scanline renderer ported from MAME and Dave's
interrupt controller and ports with MAME's (the keyboard row was read from the wrong bits and the interrupt register
was invented, so EXOS never reached its keyboard loop; Nick drew characters from a built-in font). A frame is now
the display list's (312 lines, 50.08 Hz) and the picture is the 800 x 280 a TV shows. Dave's sound is complete:
the tones' polynomial distortion, high-pass filters and ring modulators, and the noise's counter lengths, swap,
filters and ring modulator. **The EXDOS card now works** (2026-12-14): its control/status register at &18 and the
port decode are MAME's, the WD1770 runs as a 1770 and is clocked with the CPU, and both the 32 KB EXDOS 1.3 ROM
(pages &20-&21) and the 16 KB EX-DOS 1.0 EPROM boot. With the card fitted EXOS starts with or without a disk; at
the logo a key with a bootable disk starts EXDOS (whose EXDOS.INI runs IS-DOS's date and time prompts and loads
IS-DOS); without a disk, F8 in the Word Processor, the device name `EXDOS` and Return give EXDOS's command
interpreter. IS-DOS 1.0 boots from the MAME set's `isdos.zip`, `:DIR` lists its 12 files, `CHKDSK` loads and runs,
and `COPY EXDOS.INI TEST.INI` saves a file that survives a reset and comes out through `MediaBay::written`. The
Reset button now warm-starts EXOS (from the Word Processor it resumes the WP, from IS-DOS it returns to `A>`).
Program files (`.com`, `.bas`) load from a disk made in memory (2026-12-27).
Open: the key matrix's labels, wait states and the tape loader's acceleration (below).

## The machines

| Model | `model` | EXOS | RAM | Notes |
|---|---|---|---|---|
| Enterprise 64 | `Ep64` | 2.0 (`enterprise.exos20`) | 64K | the first machine; the same Nick and Dave |
| Enterprise 128 | `Ep128` | 2.1 (`enterprise.exos21`) | 128K | the common model, with the 64K video area and 64K system RAM |

The `ram` sync setting selects 64K, 128K, 256K, 512K, 1 MB or 4 MB; the model's default is its
shipped memory. RAM occupies the top pages of the 4 MB space, so the video pages (FC-FF) are always
fitted; expansion adds system pages below them. `exdos` fits the EXDOS WD1770 interface (and needs
its ROM).

## The hardware as emulated

- **CPU.** Z80A at 4 MHz. A 50 Hz PAL frame is 80,000 T-states. Accesses through a video page
  (FC-FF) take two wait states (Nick's display fetches share the RAM); system RAM and ROM take none.
- **Memory.** Four 16 KB Z80 segments, paged through Dave's ports B0-B3 into the 4 MB space. EXOS is
  pages 00-01. At reset the segments are 0, 1, 1, 0 (EXOS low mirrored at C000, as EXOS's reset
  expects). The top 64 KB is Nick's video RAM.
- **Nick.** 256 x 256 pixels, 312 lines, 50 Hz. The line parameter table (16-byte entries) defines
  every line: mode (VBLANK, PIXEL, ATTR, CH256, CH128, CH64, TPIXEL, LPIXEL), colour depth (2, 4, 16
  or 256), margins, screen address, line offset and eight palette bytes. The 8-bit colour is the
  Enterprise's interleaved R/G/B with the fixed bias. Ports 0x80-0x83. The video interrupt bit and the
  palette/border are implemented; the video renderer draws pixel modes and a built-in ASCII font for
  the character modes.
- **Dave.** Paging and wait states, the interrupt controller (1 Hz, 50 Hz/tone, Nick's video,
  keyboard), the 10 x 8 keyboard matrix, the joystick/tape inputs, and the sound through
  `StereoSynth`: three tone channels with polynomial-counter distortion (4/5/7-bit, or the variable
  17/15/11/9-bit counter when swapped), per-channel high-pass filters and ring modulators; a noise
  channel with selectable 17/15/11/9-bit polynomials, the 7-bit/variable swap, low-pass and high-pass
  filters and ring modulation; the 1-bit D/A and stereo left/right volumes.
- **EXDOS.** The card's ROM is the 32 KB EXDOS 1.3 at pages &20-&21 (the 16 KB EX-DOS 1.0 EPROM at page &20 is
  the fallback). Its WD1770 at &10-&17 (A0-A1 register, A2 ignored) and control/status register at &18-&1F (A3
  selects): the latch takes drive select 0-3, side (bit 4), `_DDEN` (bit 5, low = double density), disk-change
  reset (bit 6) and IN USE (bit 7); the status reads INTRQ (bit 1, the FDC's), disk change (bit 6, high with no
  disk) and DRQ (bit 7). One 3.5-inch drive, 720K `.img`/`.dsk` images (80 x 2 x 9 x 512; written back as the
  same raw layout, since the shared `.img` writer is the MGT's ten-sector one); `DriveActivity` reports
  `"3.5inch"`. The FDC is clocked with the CPU every 16 T-states (and at frame end), not once a frame: EXDOS
  polls it while the CPU runs, and a frame's worth of lag lost data.
- **Tape.** A deck through EXOS's EAR input (B6 bit 7), playing the standard formats the shared tape
  formats layer reads (`.tap`, `.tzx`, `.wav`, `.csw`, `.pzx`); auto-play when a program reads the
  EAR. Dave's B7 tape output is recorded at each level change while B5's REMOTE 1 motor bit is on;
  stopping the deck finishes the CSW recording. Loader acceleration is not built (open item).
- **Cartridges.** A 16 KB cartridge slot (BASIC or another EXOS extension ROM), mapped at extension
  page 04.

## References and licences

- The Enterprise's own EXOS 2.0/2.1 and the TOSEC set's programmers' notes and sources (the Nick
  demo, the 256-colour demo, the Hungarian game sources) for the port map and the LPT format.
- MAME's `ep64.cpp`, `exdos.cpp`, `nick.cpp` and `dave.cpp` (BSD-3-Clause), read as a cross-check; the EXDOS
  card's port and register wiring follows `exdos.cpp`; no code was ported.
- TOSEC 2025's `Disk Controller v1.3` and `EX-DOS EPROM` dumps (the ROMs' own code, disassembled).
- The new Dave and Nick components are Vitrine's own (GPL-3.0-or-later).

## Firmware

Local only, never committed. The firmware manager resolves each by SHA-1.

| id | file | size | SHA-1 |
|---|---|---|---|
| `enterprise.exos20` | `ep64_9256ds-0038_enter05-23-a.u2` | 32768 | `6033a0535136c40c47137e4d1cd9273c06d5fdff` |
| `enterprise.exos21` | `ep64_ep128_9256ds-0019_enter08-45-a.u2` | 32768 | `55315b20fecb4441a07ee4bc5dc7153f396e0a2e` |
| `enterprise.basic` (optional) | `ep64_basic_2.1.rom` (BASIC Interpreter v2.1) | 16384 | `03bbb386cf530e804363acdfc1d13e64cf28af2e` |
| `enterprise.exdos13` (optional) | `ep64_exdos13.rom` (Disk Controller v1.3, TOSEC 2025; the 32 KB card ROM MAME uses) | 32768 | `31c8be089526aa8aa019c380cdf51ddd3ee76454` |
| `enterprise.exdos` (optional) | `ep64_exdos.rom` (EX-DOS EPROM, TOSEC) | 16384 | `05ba161aa8796c04f227eb2d52496943ada814f2` |

The IS-BASIC cartridge that came with the machine is in the slot (`basic=false` takes it out) unless another cartridge
is. Without one the machine starts EXOS's own word processor. Its test ROM is `tests/roms/enterprise`.

## Controls

The keyboard is the real 10 x 8 matrix, as EXOS's own table has it, named by its legends: `Key A`-`Key Z`,
`Key 0`-`Key 9`, `Key F1`-`Key F8`, `Key Return` (ENTER), `Key Space`, `Key Tab`, `Key Esc`, `Key Left Shift`,
`Key Right Shift`, `Key Ctrl`, `Key Lock`, `Key Alt`, `Key Stop`, `Key Hold`, `Key Erase`, `Key Delete`, `Key Insert`.
The machine has no cursor keys: `Key Up/Down/Left/Right` are the built-in joystick's directions, which share the matrix.
`P1 Up/Down/Left/Right/Fire` is that joystick (its fire is the space bar), or one in the CONTROL 1 socket with
`joystick=Control1`; `P2 ...` is one in CONTROL 2. EXOS reads the sockets' joysticks at bit 0 of port B6, a switch for
each row in B5 (0-4 for CONTROL 1: fire, up, down, left, right; 5-9 for CONTROL 2). Tape controls `Play Tape`, `Stop Tape`, `RTZ
Tape`, `Next Tape Block`, `Prev Tape Block`, `Record Tape`; `Reset` and `Power`. `default_bindings()` maps the PC
keyboard to these, and the on-screen keyboard uses the `enterprise` shape.

## Settings

- `model` (Ep64, Ep128), `ram` (64K-4M), `basic` (bool, on), `exdos` (bool), `joystick` (BuiltIn, Control1), `auto_tape` (bool).
- Cosmetic: `dave_volume`.

## Media

- Disk: `.img` and `.dsk` (720K raw, 80 x 2 x 9 x 512), written back in the same 80 x 2 x 9 x 512 layout
  through `MediaBay::written`. EXDOS starts at the EXOS logo with a bootable disk (a key) or, without one, from
  the Word Processor's F8 prompt by typing `EXDOS`; IS-DOS's `:DIR` lists `A:`.
- Programs: `.com` and `.bas` files with EXOS's header (0, then 4 for a BASIC program or 5 for machine code, then the
  length), alone or in a zip with their other files. They go on a 720K MS-DOS disk made in memory (`program_disk.h`),
  the program also as `START`, which IS-BASIC's START key (F1) loads and runs. Of several programs the one with the
  game's whole title is the first, as TOSEC names them; else the only `.com`, else the only `.bas`. Such a disk can be
  written to and saved like any other. EXDOS is fitted by itself when such a file is opened.
- Tape: `.tap`, `.tzx`, `.wav`, `.csw`, `.pzx`, `.cdt` through the shared formats/deck. Record Tape writes a
  CSW from Dave's left-hand D/A output (register 7 bit 3, the level in register 8) while REMOTE 1 is active.
- Cartridge: `.rom`/`.bin`, a 16 KB EXOS extension ROM (BASIC 2.1 is the familiar one).

Of the TOSEC set's zips about 1,640 hold such programs; its `.img` files are 720K EXDOS disks.

## Tests and results

`src/cores/enterprise/tests/enterprise_tests.cpp` (`[enterprise]`, 10 cases):
- EXOS boots on both models (local firmware) and has written Nick's video RAM, with the 4 MHz /
  80,000-cycle frame and the 256 x 256 picture; both `[enterprise]` and `[allcores]` pass.
- A run is deterministic and a savestate halfway carries on to the same digest.
- The controller has the keyboard legends, the built-in joystick, the tape controls and the OSK.
- The media slots are present and the disk drive reports its 3.5-inch mechanism.
- EXOS's start screen appears, a key enters the Word Processor, and typed keys reach it (local).
- EXDOS starts with the card fitted and no disk, and with the IS-DOS image boots IS-DOS, whose `:DIR` lists the
  disk (local).
- IS-DOS loads and runs CHKDSK; `COPY EXDOS.INI TEST.INI` writes back through `MediaBay::written` as a changed
  737280-byte image (with the `TEST    INI` directory entry), and after a reset `:DIR` shows 13 files / 551K free
  and `TEST` (local).
- A run with EXDOS and a disk is deterministic and its savestate replays (local).
- IS-BASIC with EXDOS saves a program to a disk, which `LOAD`s and `RUN`s to 42 after a reset (local).
- IS-BASIC's SAVE to a blank CSW loads back on a fresh machine and `RUN`s to 42 (local).

Results (debug, 2026-12-21): `[enterprise]` 237 assertions in 10 cases passed; `[dave]` 1142 in 15 passed;
`[allcores]` 2867 assertions in 1 case passed.

`[dave]` and `[nick]` unit tests cover the new shared devices (paging/wait states, keyboard matrix,
interrupt time bases, a tone; the colour format/bias, a pixel-mode LPT line, the video interrupt).
`[dave]` also covers the sound's polynomial counters, distortion, the counter swap, every filter and
ring modulator, and the noise's clock sources and `2^n - 1` lengths.

## Open items

1. ~~**The key matrix's labels**~~ (done 2026-12-27): rows 5 and 7 to 9 had wrong names, Ctrl, Lock and Alt were
   missing, and the joystick pressed number keys. The matrix now follows EXOS 2.1's table (0x2F25: a column's ten rows
   together, from column 7 to column 0), checked by pressing every key at IS-DOS's prompt. What is left: the
   joysticks' second and third lines (B6 bits 1 and 2), for which no program is known.
2. **Wait states**: BF's wait-state modes (every access, opcode fetches only, none) are not modelled; a video-page
   access costs a fixed two cycles rather than waiting for Nick's slot.
3. ~~**The BASIC cartridge with EXDOS**~~ (done 2026-12-19): with EXDOS fitted the cartridge is media slot 2 (disk 0,
   tape 1). The IS-DOS disk boots IS-DOS (date and time prompts), its `BASIC` command starts the cartridge, and
   `SAVE "T.BAS"` writes the program to the disk (written back), which `LOAD "T.BAS"` reads after a reset and `RUN`s
   to 42; a savestate then replays (test).
4. **Tape loader acceleration** for EXOS's tape loader: not built, so a game takes the minutes that it took. Real tapes in
   ep128emu's format (TOSEC's `.tap`; `devices/storage/tape/formats/ep128_tape/`) load since 2026-12-28: *Nodes of Yesod*,
   *Airwolf* and *3D Star Fighter*. ~~**The SAVE round trip does not load yet**~~ (done
   2026-12-21, its test now `[enterprise]`). What was wrong: Dave's selectable interrupt clocked by a tone channel
   latched only on the rising edge of B4 bit 0, so it came every second tone-0 overflow. EXOS drives its tape output
   and times its tape input with that interrupt (and HALTs on it): the recorded half-pulses were twice the hardware
   length (leader ~424 us instead of ~212 us; bit half-pulses ~343 us and ~504 us instead of ~172 us and ~252 us)
   and the reader's HALT timing ran at half rate too. Dave now latches on every overflow, as Dave's documentation (A7 bits
   5-6: every underflow toggles bit 0 and sets bit 1) and MAME's `dave_device::update_tone_channel` have it; the
   recorded leader half-pulses are 212 us (EXOS's table: 34h leader, 2Ah bit 1, 3Eh bit 0, 56h sync). The tape
   output is Dave's left-hand output, as MAME's `dave_lh_w` wires it (the cassette level is whether the left D/A is
   non-zero; followed here for the left channel's D/A mode, register 7 bit 3 with the level in register 8),
   recorded while REMOTE 1 runs; B7 carries only the serial lines. IS-BASIC's `SAVE "T"` to a blank CSW now loads
   back on a fresh machine and `RUN`s to 42. The test also found that IS-BASIC drops the first keys after it starts
   (a Return first fixes it).
5. **Program files**: `.com` and `.bas` done 2026-12-27 (Media, above). Not yet: `.dtf` (fourteen unreleased Spectrum
   conversions, packed for one loader), programs for IS-DOS (`CD 20`-style `.com` files without EXOS's header, such as
   Infocom's; they need the IS-DOS system disk), EXOS's kind 6 (a system extension: *Cyrus Chess II*), and the
   EXOS-module `.tap`. A program outside a zip is put on the disk alone, without the files beside it.

## Decisions

- **Video RAM is the top 64 KB (pages FC-FF)**, with Nick's 64 KB address space being those pages in
  order; RAM is fitted from the top down so the video pages are always there.
- **The frame is exactly 80,000 Z80 T-states at 50 Hz**, with 312 PAL lines; Nick renders at frame
  end for now.
- **Dave owns the 4 MB address space and the paging**, because both the CPU and Nick need the same
  memory and the wait states are a Dave property; Nick is given the 64 KB view.
- **The keyboard matrix is Dave's**, not a core-side table: the core only maps controller buttons to
  row/column positions, taken from EXOS's own scan-code table.
- **The on-screen keyboard's shape is `enterprise`**, a graphite case with black keys and light
  legends.
- **Dave's sound follows the chip's documentation**, not MAME (which has the plain channels only):
  the polynomial counters shift left with the documented taps and are seeded with all ones at reset;
  the cross-coupled filters and ring modulators are evaluated once per 250 kHz tick on the previous
  tick's levels, so the feedback paths settle deterministically (see `src/devices/sound/dave/README.md`).
- **EXDOS stays off by default** (rechecked 2026-12-14): the card was an optional expansion the machine did not
  ship with, and its ROM is optional local firmware; the common brief's rule is off unless shipped, and a missing
  ROM would otherwise warn at every start. Tests and the media slot specs turn it on with `exdos=true`.
- **EXDOS 1.3 is preferred over the 16 KB EX-DOS 1.0 EPROM**: both boot IS-DOS and pass the tests, but 1.3 is the
  32 KB ROM MAME's EXDOS card uses (`exdos13.rom`, pages &20-&21) and TOSEC 2025 has it; the 16 KB EPROM stays
  supported at page &20.
- **The FDC is clocked with the CPU** every 16 T-states (like Dave's sound tick) instead of once per frame. EXDOS
  polls the FDC's DRQ/INTRQ while the CPU runs; clocking a frame at a time made a sector stream past before the
  poll saw its first byte (Lost Data).
- **EXDOS disks write back as raw 720K**: the shared `.img` writer is the MGT's ten-sector layout, so the
  Enterprise serialises its own 80 x 2 x 9 x 512 sectors off the flux. (`raw_720k_from_flux` in the core.)
- **Reset now starts Nick's list at the LPL/LPH reload address** rather than VRAM 0. The LPL/LPH latches keep
  their values through reset; EXOS's warm start reuses the display list it left in VRAM, and starting at 0 gave no
  video interrupt and a hang at &D605. On a cold boot the latches are 0xF0/0 so the address is still 0.
