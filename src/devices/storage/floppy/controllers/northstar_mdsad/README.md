<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# North Star MDS-A-D

The Horizon's double density disk controller: 5.25-inch disks of 35 tracks with ten hard sectors, of 256 bytes in single
density and 512 in double, on one side or two.

- It takes a kilobyte of memory and is only ever read. The first quarter is its PROM (the machine's to supply); in the
  others the low byte of the address read is the byte to write, the drives' orders, or a command with the status wanted.
- `NorthStarMdsad` has nothing to run: every answer is worked out from the time of the question. The sectors pass at
  300 turns a minute. The sector flag comes up at each hole and stays until the program puts it out.
- The data register gives the bytes of the sector that was under the head when the first was asked for, one a read,
  then their checksum. The real controller holds the processor until each byte has come; here they come at once.
- A write is the program's zeros, its sync byte (two in double density), the sector's bytes and a checksum, after the
  command that begins it; the next hole ends it. A disk keeps its density: one of the other can't be written over it.
- With no drive chosen the first drive's holes still reach the controller: the PROM counts 48 of them, while the motors
  come up to speed, before it chooses one.
- `read_nsi` and `write_nsi`: the `.nsi` image is the sectors in order, a second side after the first with its tracks
  from the innermost outwards. Its size (89,600, 179,200 or 358,400 bytes) says which kind of disk it is.
- Not there: the interrupt at each sector, the motors' own time-out by counted index holes (they go off three seconds
  after the last command), and formatting a disk in another density.
- Made with `single`, it is the older MDS-A of single density alone: the same drives and timing, with its PROM in two
  quarters, the write data in the third, and one register whose address holds the command, what the command takes, and
  bits for the motors, the data and the second status. Its registers are after SIMH's `s100_mdsa.c` (same author and
  licence).

Ported from SIMH's `AltairZ80/s100_mdsad.c` (MIT licence, Howard M. Harte) for the registers, orders, commands, checksum
and image layout; the timing by holes is Vitrine's. The PROM's own code (disassembled) says what it waits for.

Tests: `tests/mdsad_tests.cpp`, tag `[northstar_mdsad]`.
