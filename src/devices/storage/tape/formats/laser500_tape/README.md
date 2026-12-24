<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# VTech Laser 350/500/700 tapes

Tapes of the Laser 500 family as blocks for the tape deck and as files for the media tool. Vitrine's own, from what the
machine's ROM writes (&15A0 to &1689) and reads (&179C to &18F1).

| File | What it holds |
|---|---|
| `.cas` | the tape's bytes, its leader of &80 included |
| `.bin` | a program as it lies in memory from &8995, where BASIC's start; there is no heading. Most of the family's new software is a line of BASIC with machine code behind it |

**The signal.** 600 bits a second, the highest bit of a byte first. A bit is a short cycle (two halves of 278 us), then
two more for a one or a long cycle for a zero. The line is high in the first half of each.

**A program:** 255 bytes of &80, five of &FE, the type (&F0 BASIC, &F1 a program from memory), the name and a zero; ten
of &80 and an &FF; the start and end address, the bytes, and the sum of all of these in two bytes; then zeros.

The ROM spoils the first byte after the addresses: an &FF arrives as &F1. In a `.bin` saved from memory after that, the
&FF is put back, as otherwise the byte arrives as &81 and BASIC finds an error.

`tests/`: a program made into a tape and read back in both forms; damaged ones.
