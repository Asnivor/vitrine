<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Files for the PlayStation's memory card

`psx_card_file` says what a file is, and `psx_card_with` makes the 128K that a card with it holds. `psx_saves` and the functions
after it list, add, delete and rename the saves on a card, and `psx_card_file_of` and `psx_save_file_of` write the kinds of file
again. The PlayStation, the PocketStation and the media tool use them.

| File | What it is |
|---|---|
| `.mcr`, `.mcd`, `.mc`, `.srm`, `.psm`, `.ps`, `.ddf` | all of a card; some leave out the free blocks at the end |
| `.gme` | the same behind InterAct's DexDrive header of 3904 bytes |
| `.mem`, `.vgs` | the same behind Connectix' header of 64 bytes |
| `.vmp` | the same behind the PSP's header of 128 bytes, which is signed: only read |
| `.mcs` | one file behind its entry in the directory |
| `.psx` | one file behind its name and title, 54 bytes, from the Action Replay |
| `.psv` | one file behind the PlayStation 3's header of 132 bytes, signed too: only read |
| `BISLPS-...`, `.bin` | one file by itself |

A file goes to the first free blocks of a card. The card's list of broken sectors isn't looked at: images have none.

The layouts are from Martin Korth's PSX specifications (problemkaputt.de). The code is Vitrine's own.
