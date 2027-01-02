<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# 3DO

The 3DO Interactive Multiplayer, core id `threedo`: Panasonic FZ-1 and FZ-10, GoldStar GDO-101M and Sanyo TRY. This page keeps what its sources say, how the machine is built here and what is open.

## Sources

Read freely:

- **3DO's own patents**, which describe the chips in detail and settle most of what MAME leaves open. Facts only are used from them. Their
  "code conversion tables" are under a copyright notice and aren't copied; see "Checked against the patents".
  - US 5,596,693 and US 5,572,235: the cel's control block, its data formats, the pixel processor (PPMP) to the last gate.
  - WO 94/10644: the corner engines and how a projected pixel is filled ("Regis" and "Munkee").
  - US 5,502,462: the display list (VDL), word by word. US 5,481,275: the interpolation from 320 by 240 to 640 by 480.
  - WO 94/10641: the system as a whole.
- **MAME** @ db241df3f0, `src/mame/misc/3do*.cpp`, `src/devices/cpu/dspp/`, `src/devices/machine/cr560b.cpp` (BSD-3-Clause): the memory map, the
  registers, the DSP's instructions, the drive's commands.
- The ARM60's data sheet.

Not read: Opera and FreeDO (no commercial use), 3DO_MiSTer and portfolio_os (no licence found).

## The cel engine, from the patents

- **The four corners** of a source pixel: a0, a1 = a0 + (HDX, HDY), a3 = the next row's a0, a2 = a3 + the next row's (HDX, HDY).
- **The fill** drops the corners' fractions. Two walks go down from the topmost corner, one each way round, by a line algorithm that starts at minus the
  height and adds the width. Each row from the top to above the bottom is painted from the left walk's X to below the right one's. The bottom row and the
  right-most pixel are never painted. If the walk against the corners' order is the left one the pixel is clockwise. ACW and ACCW let each kind through,
  and TWD ends the cel if its first pixel is the wrong kind.
- **MARIA** leaves the walks out: only "Munkee" answers, which knows the signs of the corners' distances and nothing of their size. It paints one pixel or
  none.
- **The pixel processor**, for each colour:
  - Left: the source or the frame buffer, times 1 to 8, divided by 2, 4, 8 or 16. The factor is from the control word, from the source pixel's own
    multiplier bits, or the source colour's top three bits.
  - Right: nothing, the control word's AV, the frame buffer or the source. With USEAV, AV bits 3 and 4 divide it by 1, 2 or 4, bit 0 negates it, bit 1
    extends its sign, bit 2 turns the limiter off.
  - With PXOR the right side is exclusive-ored with the left, and the left's place in the sum is empty.
  - The sum is halved if bit 0 of the control word says so, then limited to 0 to 31.
  - Black (0, 0, 0) becomes red 1 unless NOBLK is set: 0 stands for the background's colour in the display.

## The display, from the patents

- **The list's first word**: bits 0-8 lines, 9-14 words that follow, 15 and 16 whether the previous and current lines' addresses are taken, 17 the previous
  line is the last current one (or goes on by the modulo), 18 the next list's address is relative, 19 480 lines, 21 video DMA, 23-25 the width.
- **Its colour words**: bit 31 clear loads the palette (bits 29-30 which colours, 24-28 which entry). 111 loads the background's colour.
- **Its control words** (110): bit 25 pixels with bit 15 set take the fixed palette (a "window"), 22 the background's colour stands in for 0, 21 the two
  sub-position bits are swapped. For windows: 19-20 and 17-18 where the vertical and horizontal sub-positions come from (0, 1, the pixel, as before), 15-16
  the same for blue's lowest bit (0, bit 0, bit 5, as before), 14 and 13 vertical and horizontal interpolation. The same for the other pixels: 8-9, 6-7,
  4-5, 3, 2. Bit 12 random low bits for the fixed palette, 11 its top bits repeated, 1 only colours from here on, 0 no vertical interpolation for a line.
- **Interpolation**: each output pixel is a mix of the four frame-buffer pixels around it. Each of those has its colour at one of its quarters, which its
  sub-position bits choose (bit 15 down, bit 0 right). The nearer, the more it counts, in quarters.

## Checked against the patents

- Filling by the rule above agrees with the patent's shortcut table in all 319 cases where that says that nothing is painted, all 262 where one pixel is
  (which pixel as well), and all 96 where it leaves the answer open (two pixels or more). It differs in 16 of 262 about the direction only, all with
  crossed sides. The table holds for corners one pixel apart.
- Weights of 1/distance^2.5, rounded to quarters, give the same as the patent's interpolation table in 222 of 256 cases and are one quarter out in 29.

## The machine

- **Time** is in ticks of 12.5 MHz, the ARM60's clock. The sound processor has 25 MHz, the converter 44,100 samples a second. A line is 7150/9 ticks; a
  field has 262 or 263 lines in turn. Everything runs in slices up to the next line, sample or timer tick; an access to Clio brings the drive and the sound
  processor up to that moment.
- **The processor waits** while the cel engine draws, until its list ends or an interrupt comes. Then the program has to say that the engine goes on.
- **Memory**: 1M, 1M and 1M of video RAM from address 0, as Madam is told that they are. The ROM is over it after a reset, until the first write there.
- **The picture** is 640 by 480 in every field, both rows of each line made from the same frame buffer. A television shows one field's rows at a time;
  here they stand still together.
- **The controllers** hang one behind the other and are read by a transfer that Madam does. The first word that comes in is what went out; then the bytes
  of each: two for a pad, four for a mouse, five for a light gun and nine for a joystick. What the bytes hold follows the system's own drivers
  and its examples for programmers. *Flying Nightmares* takes the joystick only as the first of the chain, and calibrates it. *Mad Dog McCree*
  takes the gun as either.
- **The light gun** sends how far the beam had come when it saw light, in ticks of its own clock, and how many lines it saw. Ours counts from
  where it is aimed and does not look at the picture, so a dark picture is no hindrance.
- **The kept memory** (32K) starts with its file system and nothing in it, as consoles were sold. The system in ROM does not make one. Some games do it
  themselves (*Flying Nightmares*), but *Mad Dog McCree* stays black for ever without one.

## Notes

- LCE and ACE, which only make the real engine faster, are ignored.

## Open items

In the issue tracker, under [`core: threedo`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+threedo%22).
