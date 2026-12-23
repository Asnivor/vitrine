<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# WD33C93A

`Wd33c93`: Western Digital's SCSI bus interface controller ("SBIC"), as an initiator, on a `ScsiChain`.

- **Written from** the WD33C93A data sheet, with MAME's `src/devices/machine/wd33c9x.cpp` (Tyson Smith, BSD-3-Clause,
  `licenses/MAME-amiga-BSD-3-Clause.txt`) for the register map, the status codes and the values the command phase
  register takes; checked against how NetBSD's `sys/arch/amiga/dev/sbic.c` drives it.
- **Commands:** reset, abort, assert ATN, negate ACK, disconnect, select with and without ATN, SELECT-AND-TRANSFER
  (started, and resumed where the count ran out), TRANSFER INFO and TRANSFER PAD, single bytes. A command written while
  an interrupt waits is ignored, with LCI set.
- **DMA:** `data_request()`, `dma_read()`, `dma_write()`; the control register's DM bits choose it for the data phases.
- **Not modelled:** being a target, reselection (the targets never disconnect), synchronous transfers, parity, TRANSLATE
  ADDRESS, the FIFO's read-ahead. A selection that nothing answers waits the timeout register's time.
- **Tests:** `tests/wd33c93_tests.cpp` (`[wd33c93]`).
