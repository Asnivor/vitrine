<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# EGA, VGA, ET4000 and the VIS's VGA

`EgaVga` is IBM's Enhanced Graphics Adapter, its Video Graphics Array, or Tseng's ET4000AX, as a program sees them:
the ports from 3B0h to 3DFh and the memory at A0000h.

- **By the character clock.** Registers, palette and memory are read when the beam gets to a character, so a split,
  a palette changed in every line or a bitmap that is written while it is shown come out as they should. Within a
  character nothing changes.
- **Every mode** comes from the registers: text of 8 or 9 dots with two fonts out of eight, planes, the CGA's packed
  dots, 256 colours, doubled lines and dots, panning, the split screen, and 640 by 400 and up on the ET4000 (whose own
  modes take eight bytes a character).
- **The picture** has the mode's own dots and lines and a small border, and always fills the same 4:3 screen: a monitor
  adjusted to each mode. Where the sync pulses are doesn't move it.
- **The EGA's monitor** is chosen by the machine: the Enhanced Color Display sees 64 colours in 350 lines and the
  CGA's sixteen in 200.
- **The ET4000's** segment register, its key, the extra bits of the CRT controller and eight clocks are there. Its text of
  132 columns and 16-colour modes above 640 by 480 are untested. The colour DACs with 15 and 16 bits aren't there, nor
  are its interlaced modes.
- **The VIS's** chip ("Van Gogh" in Tandy's block diagram) and palette (ADAC1) are a VGA with two windows of 64-byte steps on the
  memory as it lies, 256 colours a byte after another, 15, 16 and 24 bits, two forms of YUV, and interlace. These registers and
  the YUV decoding are ported from MAME's `vis.cpp` (BSD-3-Clause), which found them from the programs. In interlace a dot
  takes two clocks here, which makes a television's line; MAME's is half as long. No data sheet is known.
- **Left out:** the feature connector, the light pen, doubling the lines by the CRT controller's mode register, and
  skewed signals.

Times are in the machine's ticks; the machine gives the length of a dot for each clock.

Written for Vitrine from IBM's Technical References (the EGA's in *Options and Adapters*, the VGA's in *PS/2 Hardware
Interface*) and Tseng's ET4000 Graphics Controller data book; nothing is ported but the VIS's part. Tests are in `tests/`.
