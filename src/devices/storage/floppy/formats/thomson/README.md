<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Thomson disk images

- **SAP** (`.sap`): Alexandre Pukall's archive. A 66-byte header (flags, then his signature); then for each of 16 sectors
  a track a flag, a protection byte, the track and the sector, the data XORed with B3h, and a checksum. From MAME's
  `src/lib/formats/sap_dsk.cpp` (BSD-3-Clause, AJR). `read_sap` gives the sectors as a plain image, in the order of their
  numbers. The Thomson core (`cores/thomson/disk.cpp`) keeps the records themselves, so that it can write them back.
- **FD** (`.fd`) has no header: the sectors, one side after the other. Nothing here reads it.
