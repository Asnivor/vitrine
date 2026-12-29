<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sanyo LC8670

`Lc8670<Board>` in lc8670.h is the chip that is all of a Dreamcast's Visual Memory: an LC86K (`devices/cpu/lc86k`), 64K of ROM and 128K of flash memory
that can change places, a RAM of 512 bytes behind a port, a base timer, timer 0 and timer 1, two serial ports, ports 1, 3 and 7, and the display's memory.
The Board has the keys and the sound's pin; the comment above the class lists its functions.

The timers, what the registers read as, the switch between ROM and flash and the flash's unlocking follow libevmu @ d6f31e4ebc `lib/source/hw/*` (MIT,
Copyright (c) 2023 Falco Girgis). The display's lines and the signs were compared with MAME @ db241df3f0 `src/devices/cpu/lc8670/lc8670.cpp` and
`src/mame/sega/svmu.cpp` (BSD-3-Clause, Sandro Ronco).

Time is in ticks of 1/5898240 s, 180 to one swing of the crystal, as the program can change between three clocks.

## Not known

- The exact speed of the resistor's clock; it differs between units. Ours is 879236 Hz.
- How long the flash memory takes to write a page. Ours is done at once.

## Open

- The serial ports send to nobody. A transfer that needs the other side's clock never ends, as on a unit alone.
- The interface to a controller (its 512 bytes are there, the transfers are not).
- Timer 0 counting a pin, and the interrupts of the outer pins.
