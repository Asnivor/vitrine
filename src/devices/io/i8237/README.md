<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Intel 8237A DMA controller

The DMA controller of the IBM PC (one) and AT (two), the PC-98 and others. Written afresh from Intel's data sheet. It is
not the 8257 (`io/i8257/`), whose registers and modes are different.

- Single, block, demand and cascade modes; read, write and verify transfers; memory to memory; auto-initialisation;
  fixed and rotating priority; software requests; compressed timing.
- `clock()` is one clock of the chip: S0 while it waits for the bus, then S1 to S4, with SW while READY is low, and S1 only
  when the address's high byte changes. The byte moves in S4.
- The page registers are the machine's, as they are separate chips there: the host's functions are given the channel.
- A verify transfer moves nothing, but the device still gets DACK. A host that needs it gives `dma_device_verify(channel)`: the
  PC's diskette controller drops its request there (INT 13h, AH = 4).
- `I8237A<std::uint16_t>` moves words, for the AT's second controller. Its addresses still count by one, and the machine
  shifts them.

Not modelled: EOP as an input, and the early write strobe of extended-write mode, which no device here can see.

Tests: `tests/i8237_tests.cpp`.
