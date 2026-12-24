# Zilog Z80 DMA

Register decoding and counters follow MAME z80dma.cpp (BSD-3-Clause).
The X1 turbo supplies the inverted MB8877 DRQ pin and moves one byte
per grant, then withholds CPU clocks for both programmed port cycles.
The interrupt at a block's end gives the vector as it is, or with its cause in bits 1 and 2 where the interrupt control
byte asks for that (the TRS-80 Model II's disk controller test does).
There is no pin-level arbitration, pulse output or search interrupt yet.

`watch_ready` raises the interrupt on RDY that WR4's control byte can ask for (Luxor's disk controller waits for its
FD1793 with it, transfers off). A host that doesn't call it has none.

The reset command (C3) clears the modes and leaves the addresses and the block's length: Luxor's card sends it after
them, before the load.
