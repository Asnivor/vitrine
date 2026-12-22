<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NCR 5380

NCR's SCSI controller as an initiator, as the Macintosh Plus and SE use it. Its registers drive and read the bus's
lines; it arbitrates, watches the phase, and moves a byte at a time in DMA mode with DRQ and /DACK, which a Macintosh
drives with ordinary reads and writes ("pseudo-DMA").

## Origin

MAME `src/devices/machine/ncr5380.cpp` (Patrick Mackinlay, BSD-3-Clause).

## Not modelled

- The target role, selection by another initiator, block-mode DMA and parity errors.

## Tests

`tests/ncr5380_tests.cpp`, tag `[scsi]`.
