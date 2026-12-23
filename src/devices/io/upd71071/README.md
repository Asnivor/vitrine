<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NEC uPD71071 DMA controller

The four-channel DMA controller of the Fujitsu FM Towns and of machines round NEC's V50. Written afresh from NEC's data
sheet; how the FM Towns uses it is from Tsugaru (CaptainYS, BSD-3-Clause).

- The current and base registers of each channel, the BASE bit, bytes or words, addresses up or down, auto-initialisation
  of both the address and the count, terminal counts (cleared by reading the status), and the mask, which a terminal count
  sets when the channel doesn't initialise itself.
- Addresses are 32 bits wide, as the FM Towns widens them.
- The chip has no clock here: `take()` is one transfer, which the machine carries out and charges to the bus.

Not modelled: transfers between memories, cascading, software requests (the register is kept), bus modes (single, demand
and block are the machine's to pace) and rotating priority.

Tests: `tests/upd71071_tests.cpp`.
