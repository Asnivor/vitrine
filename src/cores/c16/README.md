<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Commodore C16 and Plus/4

The C16 core covers the C16, C116 and Plus/4, with PAL and NTSC variants and optional 1541/1551/1581-style
drive support. See [`docs/c16.md`](../../../docs/c16.md) for models, settings, media, firmware, tests and open
items.

## Where it comes from

`machine.cpp` derives the TED, memory map and 7501/1551 behaviour from plus4emu. The header notes
GPL-2.0-or-later and Vitrine modifications under GPL-3.0-or-later; the notice is in
`THIRD-PARTY-NOTICES.md`. The remaining top-level files name no upstream origin and are Vitrine's own.

| File | What it holds |
|---|---|
| `c16.cpp/.h` | Core factory, settings, controllers, media and frame/services integration. |
| `keyboard.cpp/.h` | TED keyboard matrix and on-screen keyboard controls. |
| `machine.cpp/.h` | TED CPU/bus/memory/serial machine implementation and disk/printer wiring. |
| `tape_media.cpp/.h` | Commodore tape-block and `.tap` media handling. |
| `tests/` | Catch2 boot, media, test-program and determinism tests. |

The core uses M6502, MOS 6551, TED 7360, the TV and CRT monitor devices, CBM 1541/1551 drives, CBM serial
printer and tape format/deck devices from `src/devices/`.
