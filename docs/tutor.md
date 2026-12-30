<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# Tomy Tutor (`tutor`)

Tomy's home computers, with a 16-bit processor from Texas Instruments. The core is in
[`src/cores/tutor`](../src/cores/tutor/README.md).

## Status

All three models start; the Tutor's BASIC and its cartridges run (`src/cores/tutor/tests`). A test ROM of our own
(`tests/roms/tutor`) covers the memory, the timer, the picture's modes and sprites, the sound, the printer and every key.

## Models

| Model | Year | ROM | Notes |
|---|---|---|---|
| Tomy Tutor (`Tutor`) | 1983 | 32K and BASIC's 16K | For the United States; the Grandstand Tutor in Britain |
| Tomy Pyuuta (`Pyuuta`) | 1982 | 32K | For Japan: the same machine without BASIC |
| Tomy Pyuuta Jr (`PyuutaJr`) | 1983 | 16K | A console: twelve buttons, no keyboard |

The Pyuuta Mk II of 1984 is left out: no dump of its ROMs is known here.

## The machine

- **Processor**: a TMS9995 with a cycle of a quarter of the 10.738635 MHz crystal, and no RAM but the 256 bytes on its own
  chip. Everything else is in the video chip's 16K.
- **Picture**: a TMS9918A, at 60 Hz. Its interrupt isn't connected: the system waits for the processor's own timer.
  The Tutor's ROM writes its letters with the picture on, a byte every 17 cycles (6.3 us), sooner than the chip can always
  take them (about 8 us), so the board must have held the processor. No schematic was found, and MAME has the processor's
  automatic wait off because tapes don't load with it, so here the chip takes every byte at once.
- **Sound**: an SN76489A at a third of the crystal.
- **Tape**: pairs of addresses at &EE00 set the output, the interrupt on its input (level 4), and two more things. From when
  the ROM uses them we take these to be the motor and the tape's sound; no schematic was found.
- **Printer**: a Centronics port at &E800, not on the Pyuuta Jr.
- A device at &E600 that the ROM looks for has never been identified. It reads as absent.

## Media

| Slot | Files | How |
|---|---|---|
| Cartridge | `.bin`, `.rom`, to 32K | Changing it turns the power off and on. The system shows it in its menu. |
| Cassette | `.wav`, `.csw` | SAVE and LOAD, in BASIC or from the drawing screens. No program on tape was found to try. |

## Sources

MAME's `tutor.cpp` (Raphael Nabet) for the memory map and the keys, `tms9995.cpp` (Michael Zapf) for the processor's cycles,
and the ROMs for the tape.

## Open items

In the issue tracker, under [`core: tutor`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+tutor%22).
