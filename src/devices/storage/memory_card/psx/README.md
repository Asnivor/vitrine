<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Files for the PlayStation's memory card

`psx_card_file` says what a file is, and `psx_card_with` makes the 128K that a card with it holds. The PocketStation uses them.

| File | What it is |
|---|---|
| `.mcr`, `.mcd`, `.psm`, `.ddf` | all of a card |
| `.gme` | the same behind InterAct's DexDrive header of 3904 bytes |
| `.mem`, `.vgs` | the same behind Connectix' header of 64 bytes |
| `.mcs` | one file behind its entry in the directory |
| `.psx` | one file behind its name and title, 54 bytes, from the Action Replay |
| `BISLPS-...`, `.bin` | one file by itself |

A file goes to the first blocks of a formatted card. The layouts are from Martin Korth's PSX specifications (problemkaputt.de). The code is
Vitrine's own.
