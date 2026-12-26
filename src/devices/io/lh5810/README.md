<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sharp LH5810 / LH5811

The LH5801's input/output port chip. `Lh5810` (header only) is ported from MAME's `lh5810.cpp` (BSD-3-Clause, Sandro
Ronco): sixteen registers, of which the ports A and B (eight lines each, with a direction register), the eight outputs
of port C, the interrupt mask and the interrupt flags work. The interrupt line follows PB7 as an input where the mask
lets it through (the PC-1500's ON key), and is read back in the mask register with PB7.

The serial part (the registers U, L, F and G: a shift register whose output is modulated by one of two clocks, which
is how the PC-1500 writes a cassette) only keeps what is written to it.

The machine passes the ports' inputs when it reads, and asks for the pins and the interrupt line when it needs them.

Used by: `pc1500`.
