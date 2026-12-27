<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
## Which model

A cartridge says MSX or MSX2 on its box. MSX2 machines run the first kind too. Japanese software may need a Japanese machine for its characters, and a few late programs an **MSX2+** or **Turbo R**.

If you have no MSX ROMs, the **C-BIOS** machines need none. They run cartridges, but not tapes, disks or BASIC.

## Loading by hand

| | |
|---|---|
| Cartridge | starts by itself |
| Disk | starts by itself, or `FILES` and `RUN "NAME"` |
| Tape in BASIC | `RUN "CAS:"` |
| Tape in machine code | `BLOAD "CAS:",R` |
| Tape saved with CSAVE | `CLOAD`, then `RUN` |

## If a cartridge hangs

Big cartridges change what the machine sees of them in one of several ways. Vitrine works it out. If it is wrong, choose the mapper by hand in the machine's menu.
