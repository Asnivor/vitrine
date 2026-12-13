<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Tandy TCC1014 GIME

Tandy's **G**raphics **I**nterrupt **M**emory **E**nhancement, the Color Computer 3's SAM, VDG, palette and memory
manager in one chip (`cores/dragon`: the CoCo 3 models). It was designed by Tandy and made in several revisions; the
CoCo 3 has the 1986 one (the 1987 revision and the HD6309 variant are not modelled).

## Origin

Ported from **MAME** `src/devices/video/gime.cpp` and `gime.h` by Nathan Woods (BSD-3-Clause), itself written from
Tepolt's GIME notes, Gault's FAQ and John Kowalski's research into mid-frame raster effects. The SAM-compatible half
uses Vitrine's `devices/logic/mc6883` (XRoar's model of the MC6883). The port keeps MAME's memory mapping, its
register behaviour, the timer's rates, the RGB palette's levels and the per-mode fetch and pixel formats; it replaces
MAME's delegates, memory banks and timers with an object the machine drives from its own clock, one line at a time.

## What it is

- **Time:** 912 ticks a line at the machine's dot clock (14.31818 MHz NTSC, 14.2375 MHz PAL), 263 lines a frame (312
  on a PAL machine). HS falls at the line's start and rises 64 ticks in; HS and FS are the machine's to poll, and the
  field sync rises at the frame's first line and falls at line 244.
- **The MMU** (&FFA0-&FFAF, MMUEN &FF90 bit 6, TR &FF91 bit 0): eight 8K task registers in two sets over 128K or
  512K of RAM; blocks 56-63 are the 32K ROM, and &FF90's MC1-0 decide where a cartridge's ROM takes its place.
  &FF90 bit 3 (MC3) puts RAM at &FE00-&FEFF, the constant vectors.
- **The registers** &FF90-&FF9F: initialization, the timer's reload and TINS rate, the IRQ/FIRQ enables and their
  pending flags, BP/LPR, LPF/HRES/CRES, the border colour, the vertical scroll and offset, and the screen's start.
- **The palette** &FFB0-&FFBF: sixteen six-bit entries, four levels a channel. The colour numbers the video and the
  border use are these values, mapped to RGB as MAME does (each channel's two bits at 0x00/0x55/0xAA/0xFF).
- **The SAM's** registers &FFC0-&FFDF, with the same bit layout as the MC6883's (V, F, P, R, M, TY): the MC6883's
  model supplies the CPU's cycle lengths (16 ticks slow, 8 fast, and the transitions) and the VDG counters the
  CoCo 1/2's video uses.
- **Native video**: text of 32, 40, 64 or 80 columns, with or without the per-character attributes (a foreground and
  a background from eight, blink, underline), and graphics of 16, 20, 32, 40, 64, 80, 128 or 160 bytes a row in 2, 4
  or 16 colours: 640 or 320 pixels wide and 192, 200 or 225 lines.
- **The VDG-compatible modes** (COCO, &FF90 bit 7): the MC6847's alpha, SG4, CG and RG modes with the SAM's V
  addressing, so the CoCo 1 and 2's software runs.
- **Interrupts:** the timer, the vertical border, the horizontal border and the three external sources (&EI0-2 are
  not connected on a CoCo 3), to the 6809's IRQ and FIRQ.

The machine gives the chip 720 pixels a line, 240 lines: the top border's 24, the body's 192 and the bottom border's
24, the body's 512 or 640 pixels centred in it.

## The character generator

The GIME's character ROM is a die dump (MAME's `gime_charset.bin`) that is not part of the CoCo 3's firmware and
that this repository cannot carry. `gime_font.inl` therefore holds:

- **0x20-0x5F**: the MC6847's own shapes (`devices/video/mc6847/mc6847_font.inl`, the rows that chip lights of its
  12-row cell), so the CoCo 1/2 character set is exact;
- **0x60-0x7F**: Vitrine's own drawings of the lower case and four symbols;
- **0x00-0x1F**: blank (the real chip has symbols there).

Text in the VDG-compatible modes uses the same glyphs, offset into the VDG's 12-row cell as the 6847 has them.

## What isn't done

- Mid-line register changes: the registers are latched when a line starts, so raster effects that change the
  palette, the scroll, the resolution or the border colour mid-line take effect on the next line (MAME goes further).
- Interlaced modes (`Interlaced graphics for the Color Computer 3`, Greg Beeley): CRES 3 is drawn as CRES 2.
- The 2-8 MB upgrade's bank register (&FF9B) and the 1987 GIME's differences.
- MOCH (monochrome on composite) and BPI (the composite phase): the composite picture is the TV decoder's in the
  core, from the palette's levels.
- The horizontal border interrupt is a 64-tick pulse, as MAME models it.
- The "infinite" field (&FF99 LPF 2) is drawn as 192 lines.

## Tests

`tests/gime_tests.cpp`: the MMU and the second task set, MC3's constant RAM, a native text mode's glyph, a native
16-colour mode's pixels, the VDG-compatible text and border, the timer's IRQ at both rates, the SAM's CPU rate, a
frame's line count and field sync, and the state round-trip.
