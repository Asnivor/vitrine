<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Commodore PET

The PET core covers Commodore PET/CBM models and their IEEE-488 disk attachments. See
[`docs/pet.md`](../../../docs/pet.md) for machines, settings, firmware, media, tests and open items.

## Where it comes from

The top-level PET files name no upstream origin and are Vitrine's own GPL-3.0-or-later source.

| File | What it holds |
|---|---|
| `pet.cpp/.h` | Core, PET model, memory/banking, CPU and peripheral implementation. |
| `keyboard.h` | PET keyboard matrix and control names. |
| `media.cpp/.h` | PET cassette and media image handling. |
| `firmware.inc` | Firmware declarations and ROM identities. |
| `tests/` | Catch2 PET boot, media and determinism tests. |

The core uses M6502, PIA 6821, VIA 6522, 6845 CRTC, CRT monitor, CBM tape and tape-format devices and the
band-limited synth from `src/devices/`.
