<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NCR 53C96

`Ncr53c96`: NCR's SCSI controller of the 53C9x family, as an initiator, with `ScsiBusDisk` targets on its bus.

Used by the Macintosh Quadra 700 (`cores/mac`), whose DAFB holds the processor for its DMA port.

- **Ported from** MAME's `src/devices/machine/ncr53c90.cpp` (BSD-3-Clause, Olivier Galibert) in what each step of a
  sequence leaves in the registers. The state machine is our own, over the levels of the bus's lines.
- **Commands:** NOP, the two resets, flush, select with and without ATN and with stop, transfer information and pad,
  the command complete sequence, message accepted, set and reset ATN. The rest give the illegal command interrupt.
- **DMA:** a word or a byte at a time, the first byte in the high half. An odd byte at the end is offered alone, unless
  the "save residual" bit is set.
- **Time:** the selection's limit and the bus's reset take what the registers ask for. The data goes as fast as the disk
  gives it, asynchronously; the synchronous transfer's registers are only kept.
- **Not modelled:** being a target, reselection (the disks never disconnect), select with ATN and three messages, parity
  errors, the 53CF9x's additions.
- **Tests:** `tests/ncr53c96_tests.cpp` (`[scsi]`).
