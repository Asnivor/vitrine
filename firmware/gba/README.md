<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Game Boy Advance firmware

Nintendo's own BIOS is copyright and **not** shipped. What ships is a free replacement, which the core uses when it doesn't find Nintendo's.

| File | What | Size | SHA-1 |
|---|---|---|---|
| `cult_of_gba_bios.bin` | the ROM inside the processor | 16384 | `756f7e25a6204d224b3cd5212f4db60c85d05889` |

**Where from:** [Cult-of-GBA/BIOS](https://github.com/Cult-of-GBA/BIOS) at commit `61158c3ca38e5742425c65ae3d7080c02f59df57`, `bios.bin`, unmodified.

**Licence:** MIT, DenSinH and fleroviux (`licenses/Cult-of-GBA-BIOS-MIT.txt`).

Its start-up screen is its own. Some programs look at what Nintendo's BIOS leaves behind or read its checksum, and those want the real one.

Like all firmware here, the file is data shipped beside the program, never compiled into it.
