<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Tangerine Microtan 65 and Micron

The Microtan core covers the Tangerine Microtan 65 and Micron. See
[`docs/microtan.md`](../../../docs/microtan.md) for machines, settings, media, firmware, tests and open items.

## Where it comes from

`microtan.cpp` derives the MAME Microtan/Micron memory map and wiring and is GPL-2.0-or-later. Keyboard and
bus modules derive BSD-3-Clause MAME sources for the MT006/MT009 keyboards and TANEX/TANRAM/bus boards.
Firmware declarations derive MAME ROM data. These rows are in `THIRD-PARTY-NOTICES.md`; Vitrine's remaining
code is GPL-3.0-or-later.

| File | What it holds |
|---|---|
| `microtan.cpp/.h` | Core, memory map, machine state, expansion bus and services. |
| `keyboard.cpp/.h` | MAME-derived hex/ASCII keyboard matrices and legends. |
| `firmware.cpp/.h` | Microtan/Micron and expansion-ROM declarations. |
| `tests/` | Catch2 boot, media and determinism tests. |

The core uses M6502, MOS 6551, VIA 6522, AY-3-8910, tape deck/formats and the one-bit/beeper and band-limited
synth devices from `src/devices/`.
