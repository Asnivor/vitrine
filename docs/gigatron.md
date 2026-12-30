<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Gigatron TTL microcomputer (`gigatron`)

**Status:** the kit's ROM v5a runs whole: the menu, its games, Tiny BASIC and MS BASIC typed at through the keyboard's
adapter, the Apple-1, the sound and the lamps; `.gt1` program files start by themselves. Not there: the 64K and 128K
memory boards, the SD card of the later ROMs, and sending a program through the Loader's own serial protocol.

Marcel van Kervinck's and Walter Belgers' kit of 2018: a computer with no microprocessor. Its processor is thirty-odd
7400-series chips at 6.25 MHz (`devices/cpu/gigatron`). There is no video chip and no sound chip either: the ROM's
native code makes the VGA signal an instruction at a time, a dot for each clock, with four voices of sound worked out
in the lines' sync, and gives the time that is left to vCPU, an interpreted 16-bit processor in which the programs are
written.

## The machine

| | |
|---|---|
| OUT | the output register: bits 0-5 the dot's colour (two bits each of red, green, blue), bit 6 the line's sync, bit 7 the field's |
| XOUT | a second register that takes the accumulator when the line's sync rises: bits 0-3 four lamps, bits 4-7 the sound, a four-bit level |
| IN | the game controller's eight buttons, a low bit for each one down (right, left, down, up, Start, Select, B, A from bit 0) |
| ROM | 64K words of 16 bits: an instruction and its operand |
| RAM | 32K |

A line is 200 clocks (160 of them dots) and a field 521 lines, which is VGA's 640 by 480 at 60 Hz with every dot four
wide. The picture here is the 160 dots by the 480 lines as the ROM sends them, so its choice of how many of each four
lines to draw (the black lines between rows are the ROM's way of giving programs more time) shows as it does on a
monitor. Nothing about the picture is in the core but the two sync bits: a ROM that sent another timing would be shown
wrongly, as a monitor would lose it.

**The keyboard.** The kit's adapter for a PS/2 keyboard puts each key's ASCII code where the controller's buttons are
read, for three fields. The keys here do the same, so BASIC can be typed at; the eight buttons are keys of their own
(the arrows, and A, B, Select and Start).

**Programs.** A `.gt1` file is segments of bytes with their addresses and an address to start at. The kit takes one
through the menu's Loader, sent bit by bit from another computer; here it is put into memory once the menu is up
(four seconds after a power-on), the picture is cleared as the Loader's is, and vCPU is pointed at its start. A program
written for a later ROM or more memory than 32K won't run.

## Firmware

`gigatron.rom`: ROM v5a (131072 bytes), from the kit's repository. The repository's own code is under the BSD 2-Clause
licence, but the ROM also carries Microsoft's BASIC for the 6502, the Apple-1's monitor and some pictures, whose terms
are their own, so it is **not shipped** with Vitrine: the firmware manager finds it where the user puts it.

## Tests

- `src/devices/cpu/gigatron/tests/`: the processor on programs of a few words.
- `src/cores/gigatron/tests/gigatron_tests.cpp` (the real ROM, local): the menu, a POKE typed into Tiny BASIC, Racer
  started with the controller, a program file.
- `tests/roms/gigatron/`: our own ROM, written as a Python file that lays the processor's instructions out
  (`gigatron.py`): it makes a whole VGA field in a loop of exactly 200 instructions a line, from tables in RAM, with
  stripes of the 64 colours and a tone.

## Sources

The kit's repository, [gigatron-rom](https://github.com/kervinck/gigatron-rom): `Docs/gtemu.c` (BSD-2-Clause) for the
processor, the ROM's source for vCPU's registers and the picture's layout in memory.

## Open items

In the issue tracker, under [`core: gigatron`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+gigatron%22).
