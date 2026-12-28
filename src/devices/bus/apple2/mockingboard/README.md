<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Mockingboard

Sweet Micro Systems' sound card for the Apple II (1981 on), which many games play their music on.

## Origin

Written for Vitrine from the card's circuit as its documentation and the data sheets of the 6522 and the AY-3-8913
give it. It uses Vitrine's `Via6522` and `Ay3891x`.

## What it does

- Two 6522s in the slot's page: the first at $00, the second at $80. The rest of the address isn't decoded, so each
  repeats every 16 bytes.
- Port A of each is an AY-3-8913's data; port B's bits 0 to 2 are its BC1, BDIR and /RESET. An address above 15 selects
  no register.
- The first chip is on the left, the second on the right. They run on the bus's 1.02 MHz.
- Either 6522 interrupts the processor (IRQ).

Not modelled: the speech chips that some of the cards had (SC-01, SSI263), and the Phasor's other mode.

## Tests

`tests/mockingboard_tests.cpp`: the timers and their interrupt, writing and reading a register of each chip, the reset
line, and the side that each is heard on. The Apple II's tests find and play the card with a program.
