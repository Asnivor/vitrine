<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Cromemco Single Card Computers (`cromemco`)

**Status:** both cards start their ROMs on the terminal: the monitor and Control BASIC. Not there: the TMS5501's
timers, interrupts and parallel port, paper tape through the terminal, and the floppy unit the MCB-216 could have.

Cromemco's S-100 cards that are computers by themselves: a Z80 at 4 MHz, ROM sockets, a kilobyte of RAM and a TMS5501
for the serial line. They went into controllers and instruments as much as into computers, and their BASIC ("Control
BASIC") is made for that.

| Model | ROMs | RAM | To start |
|---|---|---|---|
| MCB-216 (1979) | 4K at 0000: Control BASIC and the monitor | from 2000 upwards | Return twice gives BASIC's `OK`; `QUIT` goes to the monitor, its `B` back |
| CB-308 (1977) | 4K at E000: the monitor, BASIC from E400 | below the ROMs | Return twice gives the monitor (`CROMEMCO ZM1.4`); `GE400` starts BASIC, `QUIT` leaves it |

The two Returns let the ROM find the terminal's speed. Everything is typed in capitals, so the keyboard starts with its
capitals lock on.

| Port | |
|---|---|
| 00 | read: the status, as the card's PROM rearranges the TMS5501's (bits 7 and 4: ready to send; bits 6 and 3: a character has come) |
| 01 | the serial line's data |
| 02-09 | the TMS5501's other registers: not there |

The serial line is modelled as far as the ROMs use it: the two status bits, and a character taken and given in the time
9600 baud allows. The CB-308's ROMs sit at E000 and the card starts there; here a reset gives the processor a jump to
them.

There is no medium: programs are typed. The terminal is Heath's H19 (`H19Console`).

## Firmware

`cromemco.mcb216r0`, `cromemco.mcb216r1` (2K each) and `cromemco.cb308r0` to `cromemco.cb308r3` (1K each), with the
H19's three ROMs. The cards' address PROM (74904) isn't dumped and isn't needed.

## Tests

- `src/cores/cromemco/tests/cromemco_tests.cpp` (local ROMs): each card's BASIC reckons, and the CB-308's monitor.
- `tests/roms/cromemco/`: our own program for both cards (`body.asm`), which tries the RAM and echoes keys.

## Sources

MAME's `src/mame/cromemco/mcb216.cpp` (BSD-3-Clause, Robbbert).

## Open items

In the issue tracker, under [`core: cromemco`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+cromemco%22).
