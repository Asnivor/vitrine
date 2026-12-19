<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Oric

The Oric core covers the Oric-1, Atmos and Telestrat families. See [`docs/oric.md`](../../../docs/oric.md)
for machines, settings, media, firmware, tests and open items.

## Where it comes from

The ULA timing comes from the Oric MiSTer core under BSD-3-Clause and the I/O wiring is based on MAME's Oric,
Microdisc and Jasmin sources. These rows are in `THIRD-PARTY-NOTICES.md`. The remaining top-level source files
name no origin and are Vitrine's own.

| File | What it holds |
|---|---|
| `oric.cpp/.h` | Core factory, models, settings, controller and media/services implementation. |
| `machine.cpp/.h` | CPU/bus/memory state and keyboard/AY/disk peripheral wiring. |
| `keyboard.cpp/.h` | Oric keyboard matrix and on-screen controls. |
| `ula.cpp/.h` | Oric ULA line/field timing and video sync timing. |
| `tests/` | Catch2 boot, machine, media and determinism tests. |

The core uses M6502, VIA 6522, AY-3-8910, CRT monitor, WD1772, floppy drives, tape deck and Oric/WAV tape
formats from `src/devices/`.
