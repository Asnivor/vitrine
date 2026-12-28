<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Atari TIA

The television interface adaptor (C010444) of the Atari 2600 and 7800: it makes one line of picture from a few registers, has two
voices and reads the paddles and triggers. It has no memory of a picture, so a program changes the registers as the line is drawn,
and what counts is the clock in which each change arrives.

Ported from Stella (`src/emucore/tia`, GPL-2.0-or-later). Here the chip is one class, clocked a dot at a time:

- `tick()` is a colour clock. After the 228th of a line it returns true, and `line()` holds the line's 160 colours.
- Registers whose effect comes some clocks after the write wait in a short queue, with Stella's delays.
- `sprites.h`: players, missiles, ball and playfield, with their counters, HMOVE's extra clocks and the late-HMOVE cases.
- `audio.h`: the two voices as Stella's circuit has them, clocked twice a line. `sound()` is their sum as the mixer bends it.
- The paddle inputs charge a capacitor through the resistance that the machine names with `set_pot()`, in whole numbers.
- `set_revision()`: the faults of single makes of the chip that a few games show.

The CPU's access comes after the three clocks of its cycle. `waiting()` is WSYNC's hold on RDY; the machine has to look at it before
those clocks.

`tests/`: `[tia]`.
