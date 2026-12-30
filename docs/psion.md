# Psion Organisers

The core `psion2` (`src/cores/psion2`): Psion's Organiser of 1984 and the Organiser II's CM, XP, LA, LZ and LZ64.

## Status

Works, with every version of the ROM. Psion's own packs for the first model and the packs in the second software library
start by themselves: one that puts itself into the menu is chosen there, and of one with only OPL programs, the program
that leads to most of the others is run.

## The machines

| Model | Year | RAM | ROM | Display |
|---|---|---|---|---|
| Organiser (`ORG1`) | 1984 | 2K | 4K | 1 line of 16 characters |
| Organiser II CM | 1986 | 8K | 32K | 2 lines of 16 |
| XP | 1986 | 16K | 32K | 2 lines of 16 |
| LA | 1986 | 32K | 32K | 2 lines of 16 |
| LZ | 1989 | 32K | 64K, in banks | 4 lines of 20 |
| LZ64 | 1989 | 64K, in banks | 64K, in banks | 4 lines of 20 |

- **Processor:** an HD6303X (the first model: an HD6301X with its ROM inside) at 0.9216 MHz, in `devices/cpu/m6801`. A
  frame is 18,432 cycles, 20 ms.
- **The gate array** (`control_chip.cpp`): a counter that the system clocks to pick the keyboard's rows, a tick a second as
  a non-maskable interrupt, and the lines to the display, the buzzer and the voltage pump. While the machine is off the
  seconds go to the counter, whose last bit switches it on after 2048 of them at the most; the system then adds them to its
  clock and goes off again.
- **Display:** an HD44780 with its cursor and own characters. The LZ's four lines are one chip's two of forty, in pieces.
- **There is no clock chip.** The date and time are in the memory: they start where the ROM starts them, run on emulated
  time and are set in the machine's own Time menu. Vitrine never sets them from the PC.

## Power

**ON/CLEAR** (Esc or Home) turns the machine on. Off is in the main menu, and the system goes off by itself after some
minutes. Its memory stays alive, and Vitrine keeps the whole machine between sessions (`userdata/saveram`), one for each
model, version and choice of new packs. **Power** takes the battery out: everything is lost. The machine has no reset
button; **Reset** turns it off and on.

## Datapaks

Slots **B:** and **C:**, and the top slot on the Organiser II, take files: `.opk` (the Organiser II's, with or without the
`OPK` header) and `.op1` (the first model's). A pack's records are written with the pump's 21 volts as on the machine:
bits can only be cleared, so what is erased still takes its room. A file's pack that has been written to can be saved as a
file. The settings give each slot a new pack instead: a Datapak of 16K, 32K or 128K, or a 32K Rampak. Those are kept with
the memory.

A program pack is taken up when ON/CLEAR is pressed in the main menu: it adds its items there.

## Keys

The letters, Shift, Space and the arrows are the PC's. MODE is Tab, DEL is Backspace and EXE is Enter. A digit is Shift with
the letter below it.

## Open items

In the issue tracker, under [`core: psion2`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+psion2%22) and [`core: psion3`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+psion3%22).

## Sources

Psion's technical reference manual for the CM, XP, LA and LZ, Jaap Scherphuis's pages on the Organisers (facts only), and MAME's
`psion.cpp`, `psion_pack.cpp` and `hd44780.cpp` (BSD-3-Clause).
