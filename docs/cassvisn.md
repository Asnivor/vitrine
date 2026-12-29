<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Cassette Vision (`cassvisn`)

Epoch's console of 30 July 1981. The case holds levers, dials, buttons, the power supply and the modulator. The
processor comes with each cartridge, and makes the picture and the sound too.

## Cartridges

The slot takes one file of 5072 bytes: 3840 of program (a word of twelve bits in two bytes, the upper first, in the chip's own
addresses) and then 1232 of characters. A zip with the two as separate files, as MAME's list `cassvisn_cart` has them, is joined.

A game is known by its characters' SHA-1. That chooses how the cartridge's wires join the console's keys to the chip, and which
characters have slanted edges (`src/cores/cassvisn/games.cpp`). Another cartridge gets the usual wires and straight edges.

## Controls

| On the console | PC | Gamepad |
|---|---|---|
| First lever, left and right | Left, Right | the cross, the left stick |
| Up and down (below) | Up, Down | the cross, the left stick |
| Second lever | A, D | the second pad's cross |
| Push 1, 2, 3, 4 | Space, Left Ctrl, Z, X | A, B, X, Y |
| Start, Select, Aux | Return, Tab, Backspace | Start, Back, the second pad's Start |
| Course switch, a place to the left or right | Q, E | LB, RB |
| Dials 1 and 2 | I and K, J and L | the right stick |
| Dials 3 and 4 | F and H, T and G | the second pad's right stick |
| Light gun | the mouse | RT |

Four games use the push buttons for directions. Up and down (and left and right in the first two) press those there: PakPak Monster,
Monster Block, Monster Mansion, Elevator Panic. The course switch stays where it is put, and starts in the middle.

## The machine

- The processor is described in [`src/devices/cpu/upd777`](../src/devices/cpu/upd777/README.md). It runs an instruction in five halves of a
  period of the 3.58 MHz colour clock: 91 to a line, 23,842 to a frame.
- Without a cartridge nothing runs and nothing shows.
- Reset is the power switch: the console has no other.

## Where the references differ

- **34Ch** is named "A2 - A1 to A1" in the chip's list, and MAME says that this needs verifying. The programs that use it need a plain move of A2
  to A1, as PD777 has it.
- **2A8h** leaves the lowest bit out of its comparison: programs look for a sprite by its character with it (PD777).
- **100h to 17Fh** always set the new L, and neither H + K nor H + A skips on a carry, although the
  list says so. The eleven games were run with these readings.
- **Slanted edges** are not in the pattern ROMs as dumped. PD777 lists the characters by game, and so does this core.
- **The colours** are PD777's, which were taken from pictures of a console.

## Checked

- `[upd777]`: the processor. `tests/roms/cassvisn`: a cartridge of ours, which tries the processor and shows the keys, a dial and the picture.
- `[cassvisn]`: all eleven cartridges that were sold (local). A twelfth, *Grand Champion*, was never released.

## Open

- The gun's latch follows from how Big Sports 12 asks for it; it hasn't been measured.
- DISP is on while the picture is drawn: a game does its work in the vertical blank with it off, turns it on, waits for the
  picture's lines and turns it off at the next blank, once in every frame. What a line looks like that is drawn with it off isn't
  known; no game draws one, and the core leaves the picture as it is.
- The words that the program counter never comes to.
- The Cassette Vision Jr. of 1983 takes the same cartridges, with fewer controls. It isn't a model of its own here.

## Sources

- MAME @ db241df3f0, `src/devices/cpu/upd777/*` and `src/mame/epoch/cassvisn.cpp` (BSD-3-Clause, Vas Crabb).
- PD777 @ 27a1daa839 (MIT, github.com/W88DodPECuThLOl/PD777).
