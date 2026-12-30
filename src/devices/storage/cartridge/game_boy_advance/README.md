<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Game Boy Advance cartridges

`is_gba_cartridge` tells a cartridge's ROM by its header, for files that don't say it by their extension. What else is in a cartridge
(saves, clock, sensors) the core finds out: `src/cores/gba/cartridge.cpp`.

Our own code. The header is as GBATEK describes it. Tests: `src/cores/gba/tests`.
