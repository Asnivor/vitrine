<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Yamaha V9938 and V9958 video display processors

The MSX2's video chip (the V9938) and the MSX2+'s (the V9958): the TMS9918A's modes plus Graphic 4 to 7
(bitmaps up to 512 x 212 in 16 colours, or 256 x 212 in 256), Text 2 (80 columns), a 512-colour palette, sprite
mode 2 (8 a line, a colour a row), interlace, a vertical scroll and a command engine that draws in VRAM. The V9958
adds the YJK and YAE colour modes, a horizontal scroll, the left-edge mask and a CPU wait (WTE). First used by
the MSX core (`src/cores/msx`).

## Where it comes from

Vitrine's own, written from:
- Yamaha's *V9938 MSX-VIDEO Technical Data Book* (the registers, the modes and their tables, the sprites, the
  command engine and its logical operations, the status registers);
- Yamaha's *V9958 MSX-VIDEO* manual (YJK and YAE, R25-R27, WTE and CMD: section 5, pages 6-8);
- MAME's `src/devices/video/v9938.cpp` (BSD-3-Clause; Aaron Giles, Nathan Woods), from which two tables of
  numbers were taken: the command engine's timing (what a pixel or byte costs in each display, sprite and line
  setting) and Graphic 7's fixed sprite colours. The notice is in `v9938.cpp`, THIRD-PARTY-NOTICES.md and
  `licenses/MAME-v9938-BSD-3-Clause.txt`.

## The model

- **Time** is the dot clock (the master clock / 4) as an absolute count, 342 dots a line as on the TMS9918A, 262
  lines at 60 Hz and 313 at 50 Hz. Every port access carries its dot and catches the chip up; the machine calls
  `run_to()` at `next_event()` (each line's end) and at its frame's end.
- **A line is drawn whole at its end**, into a picture `kWidth` (568) dots wide with two output rows a line: an
  interlaced frame puts each field's line in its own row, and a frame that isn't interlaced repeats the line.
- **The command engine** runs in the background: each pixel or byte costs the timing table's amount, accrued
  across port accesses, so a program sees CE stay set for as long as the command takes. LMMC, HMMC and LMCM stop
  at each byte (TR) until the CPU writes R44 or reads S7.
- **The expansion RAM** (64K, off unless the machine asks for it: the Einstein 256 has it): never displayed; R45's MXC
  points the data port at it, MXS and MXD the commands' source and destination. Its address in Graphic 6 and 7 (halved,
  as the VRAM's within a bank) and SRCH's use of MXD follow MAME.
- **The mouse** on the colour bus (R8's MS set, LP clear): `move_mouse()` adds to the counts that S3 and S5 give and clear, and
  `set_mouse_switches()` sets its two buttons in S1. The Geneve 9640 has one.
- **WTE** (the V9958's wait): after each VRAM access through the data port the next port access waits an
  estimated 24 dots in the active display, 8 in the blanking; `port_ready()` gives the dot.

## Tests

`tests/v9938_tests.cpp` (`[v9938]`): every command and logical operation, the bitmap modes' pixel packing, the
line interrupt (also below the picture, where the count goes on), the ports and the 64K bank carry, the pattern and text modes with the blink, sprite mode 2 with
CC and the ninth-sprite flag, YJK, YAE, the mask and the two-page scroll, a command saved and replayed part way
through, and interlace with even/odd pages. The MSX core's `[msx2]` tests run real software on it.

## Not done

- **Access timing**: commands and CPU accesses share VRAM by the timing table's averages, not slot by slot;
  WTE's waits are estimates.
- **Sprite priority and collision positions** follow the data book's description, not a measured chip.
- **Mid-line changes**: a line is drawn at its end, so a register change part way across a line shows on the
  whole line.
- **The light pen** is absent.
