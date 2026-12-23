<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# 1801VP1-014

The keyboard controller of the Elektronika BK (`src/cores/bk`): a semi-custom gate array (К1801ВП1-014) with a matrix of
ten lines by eight columns, the shift keys as inputs of their own, and two registers on the bus.

## Where it comes from

Written for Vitrine from facts in `github.com/1801BM1/k1801`, folder `014` (CC-BY 3.0): the description of how the chip
waits for a contact, and its netlist recovered from the die. No code was taken. The code of each key, and which of the
two vectors goes with it, were read out of that netlist by evaluating its gates for all 80 places and all combinations
of SHIFT, CTRL, EC1 and EC2; the repair manual of the BK-0011 has the same table for the vectors.

## What it does

- One key at a time: while one is down no other is seen. The machine gives the chip that one key.
- A key's code is taken in once the capacitor at RP1 has charged. The time is the machine's, `set_bounce()`.
- The interrupt request is there while the code is unread, the mask is clear and it hasn't been acknowledged. Reading
  the data takes the request away.
- INIT clears the mask and the ready bit; a key still held is then taken in again. Games use it.

## Not modelled

The capacitor at RP2, which makes the chip blind for a while after a key goes up, and the codes that two or three keys
give together after INIT.
