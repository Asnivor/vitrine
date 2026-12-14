# Thomson EF9345 / TS9347 video controller

The EF9345 video controller of the Philips VG-5000, the Matra Alice 32/90 and the Thomson MC10, and its TS9347
variant. Made as a reusable device: the host supplies the 8K character generator ROM and maps the colour
numbers (0-7) through its own palette; the device owns the 16K video RAM.

## Where it comes from

Ported from MAME's `src/devices/video/ef9345.cpp` and `ef9345.h` (GPL-2.0-or-later, copyright-holders Daniel
Coulom and Sandro Ronco; the TS9347 variant by Jean-François Del Nero), itself based on Daniel Coulom's
DCVG5k/DCAlice implementation. The port keeps MAME's behaviour: the indirect register port (offset latch, R0-R7,
bit 3 executes R0), the busy flag (its periods in nanoseconds converted to the host's ticks), the 500 ms blink
phase, the 24x40/16x40/12x80 character modes, the quadrichrome (semigraphic) characters, the accented character
fonts, the video-RAM character sets selected by DOR, the border and the scanline-by-scanline rendering.

One bug was corrected over MAME: command 0x58/0x59 (KRL read) clears bit 7 of R7 with `& ~0x80`, where MAME has
`& 0x80` (which would clear the x coordinate).

## The model

- **Time** is the host's clock in ticks (`now`, passed to every access and to `update_scanline`), used for the
  busy flag and the blink timer. The host calls `update_scanline(scanline, now)` once per character row (every
  tenth scanline, with the effective scanline number, as MAME's scanline timer does).
- **The picture** is colour numbers 0-7, `kMaxWidth` (492) by `height()` (300 on the VG-5000, 270 on the Alice)
  rows; in 40-column modes the first 336 columns are used, in 80-column modes 492. The host crops the visible
  270 lines and maps the numbers to RGB. `default_palette()` is the chip's three-bit colour order: bit 0 blue,
  bit 1 green, bit 2 red (0 black, 1 blue, 2 green, 3 cyan, 4 red, 5 magenta, 6 yellow, 7 white).
- **State**: registers, indirect registers, video RAM, the rendered colour buffer, palette, timers and blink
  phase are in `sync_state`.

## What isn't done

- The 8x80 (long-code) and 40-column variable-code modes are not emulated (MAME logs them too); the 24x40,
  16x40 and 12x80 modes are.
- The KRC commands (0x40/0x41/0x48/0x49) are not emulated (MAME leaves them unhandled).

## Tests

`tests/ef9345_tests.cpp`: the register port and busy flag, the VSYNC flag, the 40/80-column widths, 24x40 text
with colours and the border, quadrichrome semigraphics, user-defined characters from video RAM, 80-column text,
and the state round-trip.
