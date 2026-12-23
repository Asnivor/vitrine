<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# 1801VP1-037

The video and memory controller of the Elektronika BK (`src/cores/bk`): a semi-custom gate array (К1801ВП1-037) that
shares 16K of dynamic memory (128K on the BK-0011M) between the picture and the processor.

## Where it comes from

Written for Vitrine from facts in the chip's reverse-engineered model, `github.com/1801BM1/k1801`, folder `037`
(CC-BY 3.0). No code was taken.

## The frame

- 6 MHz; a line is 48 words of 8 clocks (64 us), of which 32 carry the picture; a frame is 320 lines, 64 of them blank:
  48.828 Hz.
- The frame's synchronisation is three lines long and begins at blank line 21. The line counter is loaded from the scroll
  register until the end of line 23 and then counts on, 40 lines before the picture begins. That is why the register
  holds 330 octal (216) for a picture that begins at the start of the screen memory: 216 + 40 = 256.
- Bit 9 of the register clear blanks all but the first quarter. It works at once; the scroll waits for the next frame.

`run_to()` counts from the start of the first blank line, and a line begins with its blank part.

## The processor's turn

A word of the picture is read in the first half of eight clocks and the processor may have the second. What that makes of
the 1801VM1's timing was worked out by running the two chips' models together (`src/devices/cpu/k1801vm1/README.md`); the
two `reply_at` functions reproduce it to the half clock. The processor's clock is 12 MHz divided by 4 on the BK-0010 and
by 3 on the BK-0011M.

## Not modelled

The chip restarts its counters at INIT, so on the real machine the RESET instruction makes the picture jump. Here it
doesn't.
