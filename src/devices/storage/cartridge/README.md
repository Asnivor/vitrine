<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Cartridge files

Cartridges kept in a file with a heading of its own: what board it is and which ROM goes where. Each reader only says what is
in the file: the core makes the cartridge of it, and the media library shows it (`src/media/contents/cartridges.cpp`).

| Folder | Files | Where it came from |
|---|---|---|
| `cbm_crt/` | the Commodores' `.crt` (C64, C128, VIC-20, C16 and Plus/4, CBM-II) | Vitrine's own, from VICE's documentation; was in the three cores |
| `atari_car/` | the Atari 8-bit's `.car` and its board numbers | atari800's `cartridge.c` (GPL-2.0-or-later); was in the core |
| `cpc/` | the Amstrad Plus's `.cpr`, plain 16K banks, and the CPC's expansion ROMs | was `src/cores/amstradcpc/media.cpp` |
| `ibm_pcjr/` | the IBM PCjr's `.jrc`, and its ROMs alone | Vitrine's own; was `src/cores/ibmpc/jr_cartridge.cpp` |
| `mangajuku/` | the two kinds of Bandai's Denshi Mangajuku | Vitrine's own, from the cartridges themselves |
| `game_boy_advance/` | Nintendo's Game Boy Advance: whether a file is one of its cartridges | Vitrine's own |
| `super_acan/` | Funtech's Super A'Can: whether a file is one of its cartridges, and its bytes in order | Vitrine's own, from the cartridges themselves |
| `timex_dck/` | the Timex 2068's `.dck` | Vitrine's own; was `src/cores/zxspectrum/hardware/timex_dock.cpp` |
| `psion_datapack/` | the Psion Organisers' `.opk` and `.op1`, and the pack's counters | Vitrine's own, from Psion's technical manual |
| `ti99_rpk/` | the TI-99/4A's `.rpk` | Vitrine's own; was `src/cores/ti99/cartridge.cpp` |
| `x16_crt/` | the Commander X16's `.crt` | Vitrine's own, from the layout in the X16 emulator's `cartridge.h` |

Each format has its own test file beside it, with a `[folder]` Catch2 tag.
