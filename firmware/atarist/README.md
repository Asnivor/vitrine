<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Atari ST firmware

Atari's TOS and the keyboard's ROM (`keyboard.u1`) are copyright and are **not** shipped: the firmware manager finds them where
the user puts them.

What ships is **EmuTOS 1.4**, a free operating system for the ST, TT and Falcon, chosen on the Machine sheet as the TOS "EmuTOS 1.4 (free)". It
drives hard disks by itself, which Atari's TOS needs a driver on the disk for. Vitrine's own keyboard stands in
for the keyboard's ROM, so the ST runs with nothing else.

| File | For |
|---|---|
| `etos192<language>.img` | ST and Mega ST, 192K |
| `etos256<language>.img` | STE, 256K |
| `etos512<language>.img` | TT030 and Falcon030, 512K (the `atari030` core) |
| `emutos-src-1.4.tar.gz` | its complete source, as released |
| `EmuTOS-license.txt`, `EmuTOS-authors.txt` | its licence and its authors |

**Where from:** the files `emutos-192k-1.4.zip`, `emutos-256k-1.4.zip`, `emutos-512k-1.4.zip` and `emutos-src-1.4.tar.gz` of the EmuTOS project's
release 1.4 (sourceforge.net/projects/emutos), unmodified. The languages are those the core offers.

**Licence:** GPL-2.0-or-later, Copyright (C) 2001-2025 The EmuTOS development team, as its source files state. The source is
here because that licence asks for it: keep it with the ROMs in anything that has them.

**Compatibility:** games written for Atari's TOS mostly run, but some use its undocumented parts. `doc/incompatible.txt` in the
source lists those known not to.
