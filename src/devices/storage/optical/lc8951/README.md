<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# LC8951

`Lc8951`: Sanyo's CD-ROM decoder, with its buffer of 16K. The Mega-CD has it (`src/cores/megadrive/mega_cd.cpp`), and so has
the Neo Geo CD (`src/cores/neogeocd/neogeocd.cpp`).

Derived from the decoder in krikzz's Mega-CD for FPGA (`cdc.sv` in krikzz/mega-ed-pub @ 80708bec1c, MIT), whose author
measured the console for it, with the registers' bits as ares has them (`ares/md/mcd/cdc.cpp` @ 620acad1fa, ISC). Where the
two differ, this follows the first:

- The block's interrupt is there from the block's end for 940 of its 2352 bytes, or until the last status register is read.
- The last status register says that the block's registers are valid, however often it is read, for 2048 of the 2352 bytes (a guess of
  krikzz's). ares takes it away with the first read, and then the Neo Geo CD's ROM, which looks twice, loads no game.
- The upper half of register 3 repeats the transfer's interrupt.
- Without a sector the header reads 01 80 00 60.
- The interrupt needs bit 7 of the second control register.

A sector that comes while the decoder is off is lost. Wrong bytes in a Mode 1 sector are put right by its ECC when the control register asks for it, one in
each vector: SNK's discs carry one on purpose. The status says that the check was right whatever comes of it.
The subheader is read as the sector has it. The command and status bytes to the host (registers 0 both ways) aren't wired in
either console, and read FFh.

Tests: `tests/lc8951_tests.cpp`.
