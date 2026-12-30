<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Hitachi SH7021 (SH-1)

`Sh7021<Link>` in sh7021.h is the processor of Casio's Loopy: an SH-1 with 32K of ROM and 1K of RAM inside, four channels
of DMA, five timers, two serial lines, and what drives the memories outside. The Link has those; the comment above the
class lists its functions.

| File | What is in it |
|---|---|
| `sh7021.h`, `sh7021.inl` | interrupts, exceptions, DMA, the registers inside, and the time of each access |
| `sh7021_units.h`, `sh7021_units.cpp` | the timers, and the counter that refreshes dynamic memory |
| `../sh2/sh_program.h` | the instructions, shared with the SH-2 |
| `../sh2/sh2_units.h` | the watchdog and the serial lines, which are the SH7604's |

What the registers do comes from Hitachi's hardware manual. The times come from Gloopy @ a87f853d21 (GPL-3.0), whose
authors measured them on consoles: how long each access, jump, product, exception and unit of DMA takes.

## Time

- A program from outside is fetched a word at a time, and what it reads or writes holds the next fetch up. A program from
  the ROM or RAM inside shares a bus of 32 bits with its accesses, so that only what is longer than the instruction counts.
- Dynamic memory gives a word with each clock from the row that is open, and wants two more for another row. A write to
  the open row takes one more. A refresh closes the row.
- Registers inside take three clocks for each word.
- What an instruction loads from dynamic memory is there later than from elsewhere, and whoever wants it waits.
- An interrupt is looked at between instructions, but not after `ldc`, `sts` and the like, nor in a jump's slot.

`step()` does one instruction, or a unit of DMA, or waits. `set_alarm()` is how the board gets a look in at its own time.

## Open

- The timers' pins, their pairs that work together, and the pattern generator are not here. The breakpoint unit and the
  pattern registers only keep what is written.
- The serial lines work by whole bytes.
- A refresh with other settings than the Loopy's has not been measured.

Tests: `tests/sh7021_tests.cpp`, and `tests/roms/loopy`.
