<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# SCSI hard disk

A SCSI-1 disk of 512-byte sectors over an `AtaImage` (the shared image with its overlay of written sectors, so states
hold what the machine wrote and the image itself is never touched). It answers the bus's own lines: selection, then
the phases by REQ and ACK, with a seek and transfer time of an ST225N's order.

Commands: TEST UNIT READY, REZERO, REQUEST SENSE, FORMAT, READ and WRITE (6 and 10), SEEK (6 and 10), INQUIRY,
MODE SELECT and SENSE, RESERVE, RELEASE, START/STOP, READ CAPACITY, VERIFY. It calls itself a SEAGATE ST225N, which
Apple's own disk software knows.

## Origin

Vitrine's own, from ANSI X3.131-1986 (SCSI-1).

## Not modelled

- Disconnection, linked commands, parity, and bad blocks.
- Apple's vendor mode page, which later versions of HD SC Setup look for.

## Tests

With the controller: `../ncr5380/tests/ncr5380_tests.cpp`, tag `[scsi]`.
