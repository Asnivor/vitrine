<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# uPD777, uPD778, uPD774

NEC's processor of about 1980 for television games, with the program, the characters, the picture and the sound in one chip. Each cartridge of
Epoch's [Cassette Vision](../../../../docs/cassvisn.md) is one.

- `upd777.h`, `upd777.cpp`: the whole chip. `step()` runs one instruction, also a skipped one, and moves the beam with it.
- `upd777_disassembler.h`: the instructions, in the manner of the maker's list.
- `src/cores/shared/upd777_debug.h`: the debugger's services.

## The chip

- 1920 words of twelve bits, in pages of 128. The counter is a shift register of seven bits, so 127 places of a page can run.
- 128 places of seven bits. H (five bits) and L (two) point at one; most instructions leave a new L behind. The first 25 rows of four are the
  sprites.
- Four registers, a stack of three, a second pair of H and L.
- There is no frame buffer. A row is four lines high, and the program lists a sprite in every row that it stands in, at most twelve. This device
  draws a row at its end.
- `set_keys()` gives K1 to K7 for each value of the four strobes, `set_dial()` the rows up to which a dial's input is high, `aim()` the light gun.
- `sound()` is the pin's level after each step.

## Origin

- MAME @ db241df3f0 `src/devices/cpu/upd777/` (BSD-3-Clause, Vas Crabb; `licenses/MAME-consoles-BSD-3-Clause.txt`): the instructions.
- PD777 @ 27a1daa839 (MIT; `licenses/PD777-MIT.txt`): the picture, the slanted edges, the colours, the tones and their echo, the inputs.

## Not known

What is seen of a line that is drawn with DISP off (the games have it on for the whole picture), and when exactly the gun's latch is set and cleared.

## Tests

`tests/upd777_tests.cpp`: the counter, skips and their time, calls, `JPM`, keys, dials, sprites, slanted edges, the gun, a tone's length, the disassembler.
