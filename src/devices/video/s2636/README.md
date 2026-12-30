<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Signetics 2636

The Programmable Video Interface (PVI) of 1977, with the timing of the 2621 sync generator that drives it: 227 clocks of 3.55 MHz to a
line and 312 lines, of which the vertical reset takes 43. `tick()` is one clock.

It has four objects of 8 by 10 dots, doubled up to eight times, that come again down the screen with a gap of their own; a grid of 16 by
20 bars; four digits; a square wave; two analogue inputs; and 37 bytes that a program may keep things in.

- `picture()` has 184 by 269 colours, a bit each for red, green and blue. The circuit between the chip and the encoder that inverts the
  grid's and the screen's colours is included: `set_plain()` turns it off.
- Where an object stands is settled as the line begins; its row of dots, the colours and the collisions as the beam comes to them. An object
  is complete, and interrupts, when the last dot of its last row is over. The gap to its next copy is taken as that last line begins. The
  Hobby Module's monitor (`docs/vc4000.md`) shows both: it changes its letters by counting cycles, and misses the beam otherwise.
- The status registers are cleared when they are read and when the vertical reset ends, which also takes the interrupt back.
- The analogue inputs are converted during the picture, so `set_pot()`'s value shows from the next vertical reset on.
- Half a wave of the tone is as many lines as its register says and one more, and a new value waits for the next half.

Sources: Signetics' product brief of 1983; *The TV Games Computer* (Paul Holmes, Elektor, 1981), which has the register tables; the
Wikibook *Signetics 2650 & 2636 programming*, whose author measured a Voltmace Database; and MAME's `s2636.cpp` (BSD-3-Clause, Vas
Crabb) for the digits' shapes and the counting of the objects' lines. The score stands 28 dots into the grid, as the Wikibook has it. That
objects come a dot and a line after the grid's count is from the same book's pictures, which are an emulator's.

Not there: the 2622 (NTSC), and several of the chips on one bus, which some arcade machines have.

`tests/`: `[s2636]`.
