<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# SCSI hard disk

`ScsiDisk`: a direct-access target of 512-byte blocks, as an initiator's controller chip meets it: the phase and request
lines, and one byte per handshake. The bytes come from a `ScsiMedium` the machine lends it.

- **Written for Vitrine** from ANSI X3.131-1986 (SCSI-1) and X3.131-1994 (SCSI-2): selection with and without ATN, the
  message, command, data and status phases, and the commands of a direct-access device (TEST UNIT READY, REZERO UNIT,
  REQUEST SENSE, FORMAT UNIT, READ and WRITE of 6 and 10 bytes, SEEK, INQUIRY, MODE SELECT and SENSE, START STOP UNIT,
  READ CAPACITY, VERIFY and so on). READ DEFECT DATA gives an empty list.
- **Not modelled:** disconnection, linked commands, parity, synchronous transfers. MODE SELECT is accepted and ignored. The
  logical unit is the command's or the IDENTIFY message's; only unit 0 is there.
- **Tests:** `../controllers/mb89352/tests/mb89352_tests.cpp` drives it through the controller;
  `tests/scsi_disk_tests.cpp` reads its list of defects.
