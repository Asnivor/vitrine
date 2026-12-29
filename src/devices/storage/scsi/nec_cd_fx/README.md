<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# NEC CD-ROM DRIVE:FX

The PC-FX's double-speed CD drive, as a target on a SCSI bus with the number 2. It knows the SCSI-2 commands that the console's BIOS and its discs
use, and NEC's older ones (D8h to DEh) for sound, the place in a track and the disc's directory. After a new disc the first command ends
with "check condition".

Ported from MAME @ db241df3f0 `src/devices/bus/nscsi/pcfxcd.cpp` (Damian Rogers, BSD-3-Clause).

A read takes the way of the head, then a sector's time for each sector at 150 a second. The time of the way is a guess: no measurement of this
drive is known to us. The disc's sound has its own 44100 samples a second. Tests: `[nec_cd_fx]`, with the disc of `tests/roms/pcfx`.
