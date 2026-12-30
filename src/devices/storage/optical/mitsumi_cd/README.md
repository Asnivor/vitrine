<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Mitsumi CD-ROM drive

`MitsumiCd` is a drive of the CRMC line on its own interface, as Tandy's VIS has it: a data and a flag port, commands of a byte with parameters, sectors
through the port or by 16-bit DMA, sound tracks, the table of contents and the Q channel.

- Ported from MAME @ db241df3f0 `src/devices/bus/isa/mcd.{h,cpp}` (BSD-3-Clause, Carl).
- **Not as in MAME:** sectors take the time that they take on the disc (75 or 150 a second); a sound track plays up to the time that the command
  gives, and shows in the status; the Q channel says where the drive is; the volume command takes its four parameters.
- **Not measured:** the time to seek.
- The volumes are kept and given back, but don't change the sound. Ejecting and the lock do nothing.
