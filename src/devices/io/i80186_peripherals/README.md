<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# The 80186's own peripherals

`I80186Peripherals`: the interrupt controller, the three timers, the two DMA channels and the chip select registers that
share a chip with the 80186's CPU (`devices/cpu/i80186`). Used by the RM Nimbus, Mindset and Compis cores, through
`cores/shared/i80186_unit.h`, which joins it to the CPU.

Vitrine's own, written from Intel's data sheet and the 80186/80188 User's Manual, with MAME's
`src/devices/cpu/i86/i186.cpp` (BSD-3-Clause) as the second opinion. No code of it is here.

- **Timers** count every fourth clock. They are moved on when somebody looks, and `next_event()` gives the next moment
  that an interrupt or a DMA transfer hangs on. Alternate maxima, timer 2 as prescaler, external counting, the
  retrigger mode and the outputs' levels are there. In the single-maximum mode the output's low pulse of one clock isn't.
- **Interrupts**: masks, priorities, the priority mask, edge and level, cascading on INT0 and INT1, special full nesting,
  polling, specific and non-specific EOI.
- **DMA**: bytes and words, memory and I/O, both directions, synchronised by the pins or timer 2, or not at all.
  Every transfer takes 8 clocks.

Not done: the control block in memory instead of I/O, the slave ("iRMX 86") mode, NMI holding back the DMA, and the
transfer time of a word at an odd address. No machine here uses them.
