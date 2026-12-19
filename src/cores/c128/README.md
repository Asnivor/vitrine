<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Commodore 128

The C128 core covers the Commodore 128 and C128D, PAL and NTSC variants, the 40-column and 80-column modes
and C128 CP/M support. See [`docs/c128.md`](../../../docs/c128.md) for models, settings, firmware, hardware,
tests and open items.

## Where it comes from

The top-level C128 sources name no upstream origin. They are Vitrine's own GPL-3.0-or-later implementation.
Shared chips and drives used by the core have their own origin rows in `THIRD-PARTY-NOTICES.md`.

| File | What it holds |
|---|---|
| `c128.cpp/.h` | Core factory, settings, controllers, model setup and media/services. |
| `machine.cpp/.h` | 6510 and Z80 machine state, MMU/banking, serial and peripheral wiring. |
| `tests/` | Catch2 C128 boot, media, 1571, VDC and determinism tests. |

The core uses M6502, M6510 port, Z80 and Z80 tracing, CIAs, SID, CBM 1571 and tape devices, and VIC-II/VDC
rendering devices from `src/devices/`.
