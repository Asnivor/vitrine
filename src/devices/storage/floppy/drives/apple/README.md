<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple's drives

- `AppleDrive525`: the 5.25" drive, whose four stepper phases the computer drives. The head moves in quarter tracks.
- `AppleDrive35`: the 800K 3.5" drive, with its sixteen status bits on the sense line and its commands (step, motor,
  eject, clear the disk-changed flag). `follow_phases()` gives it the lines as they already are when it is selected.
- `CellHead`: a track turning under the head. It gives a controller the time of each transition, keeps the head's angle
  between tracks of different length, and makes noise where a track has more than two empty cells in a row, as the read
  amplifier does. The noise is a hash of the place and the turn, so it repeats exactly.

The disks are `formats/apple`'s images. A motor's speed is the image's cell time; the 3.5" drive's five speeds are in
the tracks' lengths.

**Ported from** MAME's `mac_floppy_device` (`src/devices/imagedev/floppy.cpp`, BSD-3-Clause): the 3.5" drive's register
addresses. The rest is new.

**Left out:** the SuperDrive (1.44 MB MFM) and the 400K drive's external speed control.

**Tests:** `controllers/iwm/tests/iwm_disk_tests.cpp`.
