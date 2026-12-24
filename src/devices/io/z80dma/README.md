# Zilog Z80 DMA

Register decoding and counters follow MAME z80dma.cpp (BSD-3-Clause).
The X1 turbo supplies the inverted MB8877 DRQ pin and moves one byte
per grant, then withholds CPU clocks for both programmed port cycles.
There is no pin-level arbitration, pulse output or search interrupt yet.

## The ZX Spectrum Next's

`set_next(true)` makes it the DMA of the Next's core (its "zxnDMA"), as MAME's `sinclair/next/specnext_dma.cpp`
(BSD-3-Clause, Andrei I. Holub) and the Next's documentation describe it:

- bit 5 of port B's timing byte announces one more byte, the prescaler: a byte then takes at least that many ticks of
  875 kHz, and in burst mode the CPU runs between bytes (`prescaler()`, `burst()`; the machine does the waiting);
- WR0 always means a transfer, never a search;
- ENABLE starts the count again, and every register can be read after a reset;
- on the Next's own port the length is the number of bytes (`set_exact_length`), on the Z80 DMA's it is one less.

Nothing changes for the other machines, which leave it off.
