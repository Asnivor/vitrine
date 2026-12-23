<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# NEC uPD7752

The speech synthesiser of the PC-6001mkII, the PC-6601 and their SR models: five formant filters driven by pulses or
noise, with a frame of parameters from the computer every 10 or 20 ms.

- **The synthesis** is cisc's `d7752.c` (2004, zlib licence), as PC6001V carries it: its amplitude and coefficient
  tables, start values, filters and interpolation. Vitrine makes the samples one at a time in the machine's own clock.
- **The handshake** (status bits, seven bytes a frame, one byte for a repeated frame, REQ's edge for the SR's interrupt)
  follows PC6001V's description and was checked against the ROMs' own routines: `voicerom.62` 0D54 to 0D98 and
  `voicerom.66` 12E2 to 1352.
- **Not done:** the five phrases in the chip's own ROM (commands 0 to 4), which nobody has dumped, are silent. The
  chip's noise source isn't known: a 17-bit shift register stands in for it.
