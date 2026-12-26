<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Altair 680b

Core id `altair680`: MITS' second computer, of late 1975, a third of the Altair 8800's size. A 6800 at 500 kHz, 1K of
RAM, a 6850 for a terminal, and a PROM of 256 bytes with a monitor.

## 1. Status

Written 2026-12-26. The tests are in `src/cores/altair680/tests/`, our own ROM in `tests/roms/altair680/`.

Tried and working:

- **The PROM monitor**: `M` shows and changes memory, `J` jumps.
- **Altair 680 BASIC** 1.1 (revision 3.2, the paper tape version): its three questions, and it calculates.

Open:

- The front panel's switches and lamps are not there: the machine is the one that starts into its monitor.
- A tape is put straight into the memory. The monitor's own `L`, which reads it through the terminal's port, and the
  cassette interface (KCACR) are not offered; nor is the cassette BASIC, which talks to that interface.
- The terminal is the Heath H19 of the Altair 8800 here. Two straps at F002h tell the monitor what kind of terminal
  it has; they read 0.

## 2. Use

- The monitor's prompt is a full stop. `M0100` shows a byte, and two digits change it; `J0000` jumps.
- A tape of S-records (`.s19`) goes into the memory when it is chosen. Chosen at the start, BASIC is started and its
  questions answered with Return: all the memory, 72 columns, and no SIN, COS, TAN and ATN. By hand, `Y` keeps them.
- Capitals only: the terminal starts with CAPS LOCK down.
- BASIC wants 8K; the default is 16K.

## 3. Hardware

| Address | What |
|---|---|
| 0000-7FFF | RAM: 1K on the board, the rest on cards |
| F000, F001 | 6850 |
| F002 | the terminal's straps |
| FF00-FFFF | the monitor |

## 4. Sources

- [MAME's mits680b.cpp](https://github.com/mamedev/mame/blob/master/src/mame/mits/mits680b.cpp) (BSD-3-Clause,
  Miodrag Milanovic and Robbbert), from which the memory map and the clock are: see `THIRD-PARTY-NOTICES.md`.
- [The Altair 680's software at deramp.com](https://deramp.com/downloads/altair/software/altair_680/): BASIC, its
  manual, VTL-2 and more.
