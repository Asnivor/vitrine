<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Apple II

The Apple II core covers the Apple II, II Plus, IIe, enhanced IIe and IIc families, and the
Pravetz 82 and 8M. See
[`docs/apple2.md`](../../../docs/apple2.md) for machines, hardware, settings, firmware, media, tests and open
items.

## Where it comes from

The files in this core are Vitrine's own GPL-3.0-or-later source: no source header or
`THIRD-PARTY-NOTICES.md` row names a ported origin for these top-level files.

| File | What it holds |
|---|---|
| `apple2.cpp/.h` | Core factory, Apple II models and banks, controllers, media, frame loop and services. |
| `cassette.h` | Tape interface declarations. |
| `firmware.h` | Declared Apple II firmware and ROM identities. |
| `keyboard.h` | Apple II keyboard matrix and control names. |
| `video.h` | Video output state and TV-decoder integration. |
| `tests/` | Catch2 Apple II boot, firmware, media and hardware tests. |

The core uses the M6502, the 6502 disassembler, the Disk II controller, tape deck and tape-format devices,
the band-limited synth and the TV decoder in `src/devices/`.
