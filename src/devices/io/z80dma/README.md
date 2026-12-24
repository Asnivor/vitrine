# Zilog Z80 DMA

Register decoding and counters follow MAME z80dma.cpp (BSD-3-Clause).
The X1 turbo supplies the inverted MB8877 DRQ pin and moves one byte
per grant, then withholds CPU clocks for both programmed port cycles.
The interrupt at a block's end gives the vector as it is, or with its cause in bits 1 and 2 where the interrupt control
byte asks for that (the TRS-80 Model II's disk controller test does).
There is no pin-level arbitration, pulse output or search interrupt yet.
