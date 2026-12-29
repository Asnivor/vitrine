<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sega Visual Memory (VMU)

Core `vmu`, in `src/cores/vmu/`: the Dreamcast's memory card of 1998, out of the console. One model. "Language" chooses between the ROM of America and
Europe and the Japanese one.

## The machine

| Part | Where |
|---|---|
| Sanyo LC8670: processor, timers, ports, display, flash memory | `devices/soc/lc8670`, `devices/cpu/lc86k` |
| ROM of 64K in that chip | firmware `vmu.bios`, `vmu.bios_japan` |
| The files that fill its flash memory | `devices/storage/memory_card/vmu` |

A frame is a sixtieth of a second, 98304 ticks of 1/5898240 s; the machine itself has no such thing. The program sets the clock to the crystal's 32768 Hz
for its own work and, in many games, to the quicker one of 879 kHz.

**The flash memory** is one medium. It takes a dump of a whole unit (`.vmu`, `.bin`, and `.dcm` with every four bytes turned round), or a game alone
(`.vms`, or `.dci` with its directory entry), which is put on an empty, formatted memory. What is written stays with that file's name in the battery saves,
as for a cartridge; without a file there is an empty one that keeps its files too.

**The keys** are port 3: the arrows, A, B, Mode and Sleep.

**The four signs** below the dots (a file, a game, a clock, and the flash memory at work) are our drawings in dots of the same size.

**A game's start.** The ROM asks for the date whenever its batteries were out, so at every power-on here. The script in `host/typing/loading.cpp` presses A
through the five parts, says yes, chooses the second mode and presses A. Shorter presses than ten frames can get lost, as the ROM looks at the keys slowly.

## Checked

- `tests/roms/vmu` has a stand-in for the ROM and a game.
- `[vmu]` runs both real ROMs and starts all 72 local games. The loading script's keys start them too, looked at one by one.
- The timing of instructions, interrupts and timers is libevmu's, whose author measured it on units.

## Open

- Two units plugged into each other, and the unit in a controller. The serial ports have nobody at the other end.
- `.vmi` files, which only say what a `.vms` is, are not read. A `.vms` of data (a saved game) isn't taken.
- How loud the buzzer is and how it sounds; ours is the bare tone.
- The speed of the display's cells: nine tenths of the way in 0.13 s, after libevmu's measurement.
