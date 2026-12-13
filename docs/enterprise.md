<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Enterprise 64 and 128 core

**Status first (2026-12-13).** Both machines boot EXOS: the RAM test ("EXOS 2.1  TESTING", a second a 16 KB
page), the ENTERPRISE logo with "(c) 1985 Intelligent Software Ltd", and a key opens the built-in Enterprise Word
Processor, which takes typed text (tested on the 64 and the 128). The worker built the core, its media slots and
debug services; the main session took it over and replaced Nick with a scanline renderer ported from MAME and Dave's
interrupt controller and ports with MAME's (the keyboard row was read from the wrong bits and the interrupt register
was invented, so EXOS never reached its keyboard loop; Nick drew characters from a built-in font). A frame is now
the display list's (312 lines, 50.08 Hz) and the picture is the 800 x 280 a TV shows. Dave's sound is complete:
the tones' polynomial distortion, high-pass filters and ring modulators, and the noise's counter lengths, swap,
filters and ring modulator. Open: BASIC and EXDOS together, the tape loader's acceleration and program-file media
(below).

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
- **EXDOS.** A WD1770 at ports 0x10-0x1F (A0-A1 register, A3 side, A4 drive), one 3.5-inch drive,
  720K `.img`/`.dsk` images; `DriveActivity` reports `"3.5inch"`.
- **Tape.** A deck through EXOS's EAR input (B6 bit 7), playing the standard formats the shared tape
  formats layer reads (`.tap`, `.tzx`, `.wav`, `.csw`, `.pzx`); auto-play when a program reads the
  EAR. Loader acceleration is a setting but is not implemented yet (open item).
- **Cartridges.** A 16 KB cartridge slot (BASIC or another EXOS extension ROM), mapped at extension
  page 05.

## References and licences

- The Enterprise's own EXOS 2.0/2.1 and the TOSEC set's programmers' notes and sources (the Nick
  demo, the 256-colour demo, the Hungarian game sources) for the port map and the LPT format.
- MAME's `ep64.cpp`, `nick.cpp` and `dave.cpp` (BSD-3-Clause), read as a cross-check; no code was
  ported.
- The new Dave and Nick components are Vitrine's own (GPL-3.0-or-later).

## Firmware

Local only, never committed. The firmware manager resolves each by SHA-1.

| id | file | size | SHA-1 |
|---|---|---|---|
| `enterprise.exos20` | `ep64_9256ds-0038_enter05-23-a.u2` | 32768 | `6033a0535136c40c47137e4d1cd9273c06d5fdff` |
| `enterprise.exos21` | `ep64_ep128_9256ds-0019_enter08-45-a.u2` | 32768 | `55315b20fecb4441a07ee4bc5dc7153f396e0a2e` |
| `enterprise.basic` (optional) | BASIC Interpreter v2.1 (TOSEC) | 16384 | `03bbb386cf530e804363acdfc1d13e64cf28af2e` |
| `enterprise.exdos` (optional) | EX-DOS EPROM (TOSEC) | 16384 | `05ba161aa8796c04f227eb2d52496943ada814f2` |

The machine boots to EXOS's built-in word processor without the BASIC cartridge, which is correct.

## Controls

The keyboard is the real 10 x 8 matrix, named by its legends: `Key A`-`Key Z`, `Key 0`-`Key 9`,
`Key Return`, `Key Space`, `Key Tab`, `Key Esc`, `Key Shift`, `Key Stop`, `Key Hold`, `Key Erase`,
`Key F1`-`Key F8`, the cursor keys and the editing keys. The numeric keypad doubles as the built-in
joystick: `P1 Up/Down/Left/Right/Fire` (8/2/4/6/5). Tape controls `Play Tape`, `Stop Tape`, `RTZ
Tape`, `Next Tape Block`, `Prev Tape Block`; `Reset` and `Power`. `default_bindings()` maps the PC
keyboard to these, and the on-screen keyboard uses the `enterprise` shape.

## Settings

- `model` (Ep64, Ep128), `ram` (64K-4M), `exdos` (bool), `auto_tape` (bool),
  `accelerate_loaders` (bool, not implemented yet).
- Cosmetic: `dave_volume`.

## Media

- Disk: `.img` (720K raw, 80 x 2 x 9 x 512) and `.dsk`; write-back through the shared disk writer.
- Tape: `.tap`, `.tzx`, `.wav`, `.csw`, `.pzx`, `.cdt` through the shared formats/deck.
- Cartridge: `.rom`/`.bin`, a 16 KB EXOS extension ROM (BASIC 2.1 is the familiar one).

The TOSEC set's enterprise games are `.com`, `.bas`, `.dtf`, `.img` and ZX Spectrum conversions; the
`.img` files are the 720K EXDOS images and are the ones the disk slot takes.

## Tests and results

`src/cores/enterprise/tests/enterprise_tests.cpp` (`[enterprise]`):
- EXOS boots on both models (local firmware) and has written Nick's video RAM, with the 4 MHz /
  80,000-cycle frame and the 256 x 256 picture; both `[enterprise]` and `[allcores]` pass.
- A run is deterministic and a savestate halfway carries on to the same digest.
- The controller has the keyboard legends, the built-in joystick, the tape controls and the OSK.
- The media slots are present and the disk drive reports its 3.5-inch mechanism.

`[dave]` and `[nick]` unit tests cover the new shared devices (paging/wait states, keyboard matrix,
interrupt time bases, a tone; the colour format/bias, a pixel-mode LPT line, the video interrupt).
`[dave]` also covers the sound's polynomial counters, distortion, the counter swap, every filter and
ring modulator, and the noise's clock sources and `2^n - 1` lengths.

## Open items

0. **EXDOS hangs EXOS's start** (found 2026-12-13): with the EXDOS card fitted, with or without a disk and on
   either model, EXOS never reaches its logo: it loops at &C4E2-&C4FE in segment 0, calling its ROM-list walk (&C647)
   while the flag at &BFC0 stays non-zero. The ROMs are now where MAME puts them (BASIC from segment &04, EXDOS at
   &20), which did not change it; the card's status port (&18) and its interrupt are the next suspects. EXDOS is off
   by default until this is found, so the machine starts (the tests always ran with it off).
00. **The key matrix's labels** (found 2026-12-13): some positions do not do what their names say. The control at
   row 7, column 4 ("Key Shift") acts as HOLD (it freezes output, as MAME's matrix has it there), and row 0, column 7
   ("Key Space 2") as a shift; yet row 7, column 3 types 0 and row 5, column 4 deletes, as our table says and MAME's
   does not. The on-screen keyboard is laid out as the machine's, with "Key Space 2" shown as the left SHIFT; the
   table should be checked position by position against EXOS's own key table (its decode in segment 0).
1. **Wait states**: BF's wait-state modes (every access, opcode fetches only, none) are not modelled; a video-page
   access costs a fixed two cycles rather than waiting for Nick's slot.
2. **Extension ROM pages.** EXOS scans pages 04-07 for `EXOS_ROM` headers; BASIC and EXDOS are mapped at pages 05
   and 06 as a best guess. A standard mapping should be confirmed and both fitted together.
3. **Loader acceleration** for EXOS's tape loader: not built. No recorded Enterprise tape exists in the local media:
   TOSEC's Enterprise set holds file images (`.com`, `.prg`, `.bas`, and a `.tap` that is an EXOS module file, not
   a tape signal), so there is nothing to load from tape or to test an accelerator against. The way to load that
   software quickly is item 4 (2026-12-13).
4. **`.dtf`, `.com`, `.prg`, `.bas` and the EXOS-module `.tap`** are not loader media yet; the `.img` disks and
   the cartridge are. A program-file slot (an EXDOS disk built in memory holding the file, or the file put into RAM as
   EXOS's loader would) would make TOSEC's 1,500 `.com` files load at once.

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
