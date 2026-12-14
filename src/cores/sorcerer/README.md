# Exidy Sorcerer core

The Exidy Sorcerer and Sorcerer II (core id `sorcerer`). The design, the research and the status are in
[`docs/sorcerer.md`](../../../docs/sorcerer.md).

- `sorcerer.cpp`: the machine: the Z80 at 2.106 MHz, the memory map (including the power-on monitor shadow), the
  64 x 30 character display with the ROM and RAM character generators, the CRT monitor, the ports (the UART and
  its cassette interface, the keyboard matrix, the cassette motors and baud rate, the parallel port's DAC and
  printer), the ROM-PAC, the .snp snapshot loader, and the services.
- `keyboard.*`: the keyboard matrix and the on-screen keyboard's layout.
- `micropolis.*`: the Micropolis disk controller at &BE00-&BE03 (drives, sector data, writes), from MAME's
  `micropolis.cpp` (BSD-3-Clause) and the Sorcerer CP/M 2.2 BIOS on the local disks.

The cassette UART, the keyboard matrix and the snapshot format follow MAME's sorcerer driver (GPL-2.0-or-later);
MAME's `sorc_cas.cpp` and `sorc_dsk.cpp` (BSD-3-Clause) gave the cassette encoding and the disk layout. The
video/disk unit's FD1793 uses the shared WD1772/FD1793 controller. See `THIRD-PARTY-NOTICES.md` and
`licenses/MAME-sorcerer-GPL-2.0-or-later.txt`; the shared disk format is
`src/devices/storage/floppy/formats/sorcerer/`.
