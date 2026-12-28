<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# NEC uPD7725 and uPD96050

NEC's signal processor of 1985 and its larger sister. In the Super Nintendo's cartridges the first is Nintendo's DSP-1 to DSP-4, the second Seta's
ST010 and ST011.

## Where it comes from

ares' `ares/component/processor/upd96050` (ISC), commit 620acad1fa. Rewritten.

## The model

- One instruction in each cycle; a move, a sum and both pointers' steps in the same one. The product is ready for the next.
- The port to the outside has eight or sixteen bits, and stops the program only where the program itself waits for it.
- `load()` takes the chip's ROM in both forms that dumps have.
- Left out: the serial port, the interrupt and DMA, which no cartridge uses.

Tests: `[upd7725]`.
