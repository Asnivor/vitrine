<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Saturn's backup memories

The console keeps saved games in 32K of its own, and in the Backup Memory cartridge's 512K. The BIOS lays both out in the same way.
The console, and the media tool, read and write them with these functions.

| File | What it is |
|---|---|
| `.bkr` | the console's memory as it is; `.bcr` the cartridge's |
| `.ram`, `.bin` and others | either one with a byte that means nothing before each, as the bus gives them |
| `.sav` | both, one after the other, in the same way |
| `.bup` | one save behind a header of 64 bytes |

A memory is blocks of 64 bytes (the console's), 512 or 1024. "BackUpRam Format" fills the first block, and the second is empty. A save's first block
begins with 80000000h and the others with 0. The rest of its blocks, one after another, hold the name (11 letters), the language, a comment of 10, the date in
minutes since 1980 and the length, then the numbers of its other blocks, a zero, and the data. The list of numbers may itself go on into further blocks.

The layout was worked out from the descriptions in slinga's Save Game Copier and of cafe-alpha's `.bup`. The code is Vitrine's own.
