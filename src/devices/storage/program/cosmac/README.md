<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Program files of the CDP1802 machines

`read_cosmac_program` turns the files people keep COSMAC programs in into bytes and addresses:

| File | What it is | Where it goes |
|---|---|---|
| `.hex` | Intel HEX, or a listing (`:0000 F8 50 A8 ...`) | where its lines say |
| `.ch8`, `.c8` | A CHIP-8 program | 0200, above the interpreter |
| `.c8x` | A CHIP-8X program (colour) | 0300 |
| `.bin` | Machine code if its first byte is one that programs begin with (`90`, `F8`, `C0`, ...), else CHIP-8 | 0000 or 0200 |
| `.ram`, `.cos`, others | Machine code | 0000 |

The checksums of Intel HEX records are not checked: hand-typed files with wrong ones are common, and they ran.

Written for Vitrine. Tests: `tests/cosmac_program_tests.cpp` (`[cosmac_program]`).
