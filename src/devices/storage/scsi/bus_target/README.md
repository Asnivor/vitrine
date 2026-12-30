<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# A drive on a SCSI bus

What every drive that answers on the bus's own lines has in common: selection at its ID, the message, command, data,
status and message phases by REQ and ACK, the sense data, and a block's buffer. A drive derives from it and says what
its commands do. `../bus_disk` is a hard disk and `../apple_cd` Apple's CD-ROM drive; the controllers that drive them
are `../ncr5380` and `../controllers/ncr53c96`.

The only virtual calls are once a command and once a block.

## Origin

Vitrine's own, from ANSI X3.131-1986 (SCSI-1).

## Not modelled

- Disconnection, linked commands and parity.

## Tests

With the controller: `../ncr5380/tests/ncr5380_tests.cpp`, tag `[scsi]`.

Direct tests: `tests/scsi_bus_target_tests.cpp`, tag `[bus_target]`.
