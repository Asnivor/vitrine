<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Victor 9000 (Sirius 1) disks

The disks of Chuck Peddle's machine: Commodore's GCR at one bit rate on every track, in a drive that turns at one of
nine speeds. 80 tracks a side, 11 to 19 sectors of 512 bytes: 612 KB on one side, 1.2 MB on two.

`VictorDisk` holds the tracks as bits. `from_sectors()` lays an image's sectors out as the machine's own formatter
does, and `sectors()` reads them back.

`from_flux()` (`victor_flux.cpp`) makes one of an Applesauce flux image (`.a2r`): of each track the reading with the most
sectors that are right, one turn of it, cut where the same data comes round again.

An image is just the sectors in order, all of the first side and then all of the second: 626,688 or 1,224,192 bytes. The
first sector is a label, with the size of a sector at byte 26, the motor's speeds at 38 and the zones at 56.

Ported from MAME's `src/lib/formats/victor9k_dsk.cpp` by Curt Coder (BSD-3-Clause;
`licenses/MAME-victor9k-BSD-3-Clause.txt`): the zones, the layout of a track and the checksums.

## Tests

`tests/victor_disk_tests.cpp`: the zones, sectors laid out and read back, the same through a flux image, a write, a
state.
