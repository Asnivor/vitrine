<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
Choose the Poly-88 for programs on cassette (`.cas`) and the Poly-8813 for disks (`.pm` and `.pms`). A disk opened from your game folder starts on the right one by itself.

## Poly-8813

Put a system disk in drive 1. It starts to a `$`, or straight to its own menu if it is a games disk.

- `L` lists the disk in drive 1, and `L <2<` the one in drive 2.
- `BASIC` starts BASIC. `LOAD,NAME` loads a program from drive 1 and `LOAD,<2<NAME` one from drive 2. Then type `RUN`.
- To run a program from a disk that has no system on it, start with a system disk in drive 1 and put the other in drive 2.

The disk images made for Bob Bybee's PolyMorphic emulator work if they have 350 sectors or fewer. The larger ones, such as `SYSTEM.PM`, don't fit the real machine's drives. Use `EXEC961.PM` instead.

## Poly-88

At switch-on the screen shows only a cursor.

- Ctrl-C starts Tiny BASIC.
- `P`, the tape's name and Return loads a tape. Tapes opened from your game folder do this for you.
- Ctrl-Z shows the processor's registers and the memory.
