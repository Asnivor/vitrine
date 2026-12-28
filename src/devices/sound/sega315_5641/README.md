<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sega 315-5641

`Sega315_5641`: the voice of the Sega Pico (`src/cores/pico`), marked D77591 by NEC. It is a [uPD7759](../upd7759/README.md) at twice the clock,
1.28 MHz, that is always a slave, and a queue of 64 bytes that it takes its data from.

- **Origin:** MAME's `src/devices/sound/315-5641.cpp` and `src/mame/sega/segapico.cpp` @ db241df3f0 (BSD-3-Clause).
- **A start** puts four bytes in front of the data, those that a uPD7759 reads before any message. That is MAME's finding from the games.
- **The interrupt** comes when the last byte is taken. MAME also has one when the queue is filled again; this hasn't.
- **Not known:** what the control port's lower byte does (notaz's notes see three bits that vary, perhaps a filter), and whether the interrupt can be
  turned off there. Nobody has published measurements of the chip.

Tests: `tests/sega315_5641_tests.cpp`.
