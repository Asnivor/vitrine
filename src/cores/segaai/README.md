<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sega AI Computer (`segaai`)

Sega's 1986 computer for small children: cards, tapes with speech and data on their two tracks, a touch panel and a voice.

| File | What it is |
|---|---|
| `segaai.*` | The machine: its memory, ports, interrupts and panel |
| `card.*` | The software cards and the 256K ones' banks |
| `tape_drive.*` | The cassette mechanism, which the machine works by itself, its reel counter and the narration |
| `tape_receiver.*` | The data track's sound to bits, for the 8251 |
| `tape_layout.*` | Where on a recording each count of the reel is |
| `cpu_debug.h` | The debugger's services for the V20 |

The memory and port maps, the interrupts and the cards' banks come from MAME's `segaai.cpp` and `bus/segaai/rom.cpp`
(Wilbert Pol, Fabio Priuli, BSD-3-Clause); MAME's driver doesn't play the tapes. The tape is Vitrine's own, from the ROM's
code and from the recordings. Everything known, and how, is in [`docs/segaai.md`](../../../docs/segaai.md).
