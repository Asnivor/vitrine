<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Yamaha YM3802 (MCS)

`Ym3802` is the MIDI Communication and Service Controller on Sharp's CZ-6BM1 card for the X68000.

- **Transmitter**: its rates and formats, the 16-byte FIFO, real-time messages in front of it, active sensing.
- **Timers**: the general timer and the MIDI-clock timer, each 14 bits of 8 us (4 us with R66 set for a 0.5 MHz CLKM).
- **Counters**: click, playback and recording, with the interpolator that cuts a MIDI clock into 1 to 15.
- **Interrupts**: the eight sources with their enables, clears and vector.

Written from the register descriptions in Masahiko Kuwano's *Outside X68000* (1993), pp. 93-108; no code was ported.

Assumed, where the book says nothing:

- The lowest-numbered interrupt goes first, and one that happens while disabled is forgotten.
- The playback counter interrupts at each count while it is at or below zero, and starting it keeps its value.
- The transmitter is idle after 250 ms (active sensing has to come within 300).
- FB is continue and FC stop, as in MIDI; the book has the two words the other way round.
- R05's vector-enable bit is ignored: the vector is always given.

**Not there:** MIDI IN, so also the address hunter and MIDI THRU; tape synchronisation (FSK); the click output; the
external I/O pins, which read as ones.

Used by `cores/x68000`. Tests: `tests/ym3802_tests.cpp`.
