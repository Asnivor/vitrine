<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# .comx, .pecom and .tmc600 programs

The program files of the COMX-35, the Pecoms and the TMC-600: a byte for the kind, four letters for the machine (`COMX`,
`P-64`, `TMC6`), then words with the high byte first, then the program.

| Kind | Words | The program goes |
|---|---|---|
| 1, machine code | start, end, entry | to its start |
| 2, BASIC | the end of the program, the end of all, strings, arrays, end of data | to 4400 (COMX), 0200 (Pecom), 6300 (TMC-600) |
| 3, F&M BASIC | the same | to 6700 (COMX) |
| 5, data | | refused: a program's own data |
| 6, BASIC | the same, counted from the program's start | as kind 2 |

The five words go where the machine's BASIC keeps its pointers: offsets 81, 83, 92, 94 and 99 of page 42 (COMX), 00
(Pecom) or 61 (TMC-600). Intel HEX files are read too, with `storage/program/cosmac`.

## Where it comes from

Vitrine's own, from the files and from watching each machine's BASIC save and load its own programs. The names of the
kinds are from the documentation of the Emma 02 emulator, whose files these are.

## Tests

`tests/comx_program_tests.cpp` (`[comxprogram]`).
