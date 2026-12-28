<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sharp LH5810 / LH5811

The LH5801's input/output port chip. `Lh5810` (header only) is ported from MAME's `lh5810.cpp` (BSD-3-Clause, Sandro
Ronco): sixteen registers, of which the ports A and B (eight lines each, with a direction register), the eight outputs
of port C, the interrupt mask and the interrupt flags work. The interrupt line follows PB7 as an input where the mask
lets it through (the PC-1500's ON key), and is read back in the mask register with PB7.

The serial sender is our own, from Sharp's technical reference manual and what the PC-1500's ROMs do with it: a byte
written to L goes out as a start bit, the eight bits (lowest first) and two stop bits, and the "sent" flag of IF comes
back when it has gone. The output is a tone by the bit: F's low three bits choose a 1's tone and the next three a 0's
(1/64 to 1/1024 of the clock), F's bit 6 lets the tones out, and G's low three bits choose the bit rate (1/32 to
1/4096 of the clock). The bits change where the bit rate's divider turns over, so a bit always holds whole periods
of its tone, and a byte waits in L for the next turn. The bit rate's clock is read as a level in the mask register's
top bit, and a write to register 4 starts it again from its low half: the PC-1500 reads a tape by restarting it at
an edge of the tone and counting the tone's edges in one period (eight is a 0, sixteen a 1). The receiver (U, the
"received" flag) and the external clocks only keep their registers.

The machine passes the ports' inputs when it reads, and asks for the pins and the interrupt line when it needs them.

Used by: `pc1500`.
Tests: `src/devices/io/lh5810/tests/lh5810_tests.cpp`.
