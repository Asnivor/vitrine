<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# CR-560-B

`Cr560b`: Panasonic's double-speed CD-ROM drive, as the 3DO has it.

- A command is seven bytes. Its answer begins with the command's own byte and ends with the drive's status. Only 08h, abort, is one byte and has none.
- The status: 80h door closed, 40h disc in, 20h motor, 10h error, 08h done, 04h playing, 02h double speed, 01h ready.
- Read (10h) sends its sectors first and answers after the last byte. A sector that hasn't been taken holds up the next.
- Set mode (09h) chooses the bytes of a sector (2048, 2340, 2352) and the speed.

`run(ticks)` moves time on; the board looks at `status_ready()` and `data_ready()` and takes bytes with `read_status()` and `read_data()`.

Ported from MAME @ db241df3f0 `src/devices/machine/cr560b.cpp` (BSD-3-Clause).

Open:

- **Seeks and the motor's start take no time.** Nothing measured was found, so a game loads faster here than on the machine.
- The play commands answer and end in time but make no sound. The 3DO reads audio sectors and plays them through its own chip.
- Commands that nobody has documented are answered as errors.
