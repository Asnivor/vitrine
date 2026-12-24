<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple 1 programs

Files that hold a program for the Apple 1 and where it goes in memory.

| File | Contents |
|---|---|
| `.snp` | `LOAD:`, the address (high byte first), `DATA:`, the bytes. MAME's format |
| `.txt`, `.mon`, `.hex` | what a user would type into the Woz Monitor: `0300: A9 00 20 EF FF`, a line that goes on from the last one (`: 4C 00 03`), and `0300R` to start it |
| `.hex` | Intel HEX too: a file that begins with `:`. Each line's checksum is tested |

Vitrine's own code. The snapshot's layout is as MAME's driver documents it (`src/mame/apple/apple1.cpp`, BSD-3-Clause,
R. Belmont); the text's grammar is the monitor's, from its listing in the Apple 1 manual. The tests are in `tests/`.
