<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sega 315-5641

`Sega315_5641`: the voice of the Sega Pico (`src/cores/pico`), marked D77591 by NEC. It is a [uPD7759](../upd7759/README.md) at twice the clock,
1.28 MHz, that is always a slave, and a queue of 64 bytes that it takes its data from.

- **Origin:** MAME's `src/devices/sound/315-5641.cpp` and `src/mame/sega/segapico.cpp` @ db241df3f0 (BSD-3-Clause).
- **A start** puts four bytes in front of the data, those that a uPD7759 reads before any message. That is MAME's finding from the games.
- **The interrupt** comes with each byte taken while at least half the queue is free. MAME has it when the last byte is taken, but "Math Antics With
  101 Dalmatians" shows that the chip asks sooner: its handler takes 38h free bytes or more for a queue that ran dry and starts the message again, and
  otherwise adds 14 bytes at the most. Where exactly it asks isn't known; half is our choice, which suits that driver and Sega's own.
- **Not done:** the control port's lower byte. Bits 0 to 2 are an attenuation, 0 the loudest: the same book works them out from its fade. How much a step
  is, what bits 6 and 7 choose (they come with each sample in Sega's driver, perhaps a filter), and whether the interrupt can be turned off aren't known.
  Nobody has published measurements of the chip.

Tests: `tests/sega315_5641_tests.cpp`.
