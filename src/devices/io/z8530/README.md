<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Zilog Z8530 SCC

Vitrine's own code, from the register descriptions in *Inside X68000* (pp. 305-352) and Zilog's data sheet.

- Asynchronous, a character at a time: a three-byte receive FIFO with overrun, a transmitter timed by the baud rate generator, the modem lines.
- Interrupts: receive (first, every or special only), transmit and external/status on both channels, their priority, the vector with status high or
  low, in service until "reset highest IUS".

Left out: the synchronous and SDLC modes, the digital PLL, the zero-count interrupt, DMA request pins, and anything listening to the transmitter.

Used by the Sharp X68000, whose mouse is on channel B.
