<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# CPS Changer

Capcom's CPS Changer of 1994, which plays the maker's arcade boards at home with Super Famicom pads.

| File | What it is |
|---|---|
| `cpschanger.*` | the console and the CPS-1 board: the memory maps, the inputs, the sound |
| `cartridge.*` | one game's boards: its ROMs and how its chips are wired |
| `kabuki.*` | the decryption that Capcom's Kabuki Z80 does |
| `rom_set.*` | finds a game among the files of an archive, whatever they are called |
| `rom_table.h` | the known games and their ROMs |

It is built from these parts of `src/devices/`: [`cpu/z80`](../../devices/cpu/z80),
[`nvram/nmc93c46`](../../devices/nvram/nmc93c46), [`sound/msm6295`](../../devices/sound/msm6295),
[`sound/qsound`](../../devices/sound/qsound), [`sound/ym2151`](../../devices/sound/ym2151),
[`video/cps1`](../../devices/video/cps1).

Parts follow jtcores (`b22b813d459f`), MAME (`db241df3f0`). The head of each file says what was taken and under which
licence.

What is emulated, how it was checked and what is open is in [`docs/cpschanger.md`](../../../docs/cpschanger.md).
`tests/` holds its tests, some of which need the machine's own ROMs or software and are skipped without them; the test
ROM is in [`tests/roms/cpschanger`](../../../tests/roms/cpschanger).
