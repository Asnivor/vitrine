<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Files for the Dreamcast's Visual Memory

`vmu_file` says what a file is, and `vmu_flash_with` makes the 128K of flash memory that a unit with it would have. `vmu_saves` and the
functions after it list, add, delete and rename the files on one, for the media tool.

| File | What it is |
|---|---|
| `.vmu`, `.bin` | the whole flash memory |
| `.dcm` | the same with every four bytes turned round, from the Nexus memory card |
| `.vms` | a game by itself |
| `.vmi` | a 108-byte import header that names the `.vms` resource beside it |
| `.dci` | a game or saved data behind its entry in the directory, turned round like a `.dcm` |

A game goes to the first blocks, with its chain in the table and an entry in the directory; the root block, the table and the directory are where the
Dreamcast puts them on a unit of 200 free blocks. The layout is from Marcus Comstedt's description. The code is Vitrine's own.

A `.vms` has no sign of its own: it is taken for a game if it begins with a jump, has a name in its second block, and one to three pictures.
