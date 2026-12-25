<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Commodore PET

The PET core covers Commodore PET/CBM models and their IEEE-488 disk attachments. See
[`docs/pet.md`](../../../docs/pet.md) for machines, settings, firmware, media, tests and open items.

## Where it comes from

`superpet.h` is derived from MAME's `src/devices/bus/pet/superpet.cpp` (BSD-3-Clause, Curt Coder), and the 8296's map follows the
community's dumps of its logic arrays. The other files are Vitrine's own GPL-3.0-or-later source.

| File | What it holds |
|---|---|
| `pet.cpp/.h` | Core, PET model, memory/banking, CPU and peripheral implementation. |
| `superpet.h` | The SuperPET's boards but for the 6809: window RAM, ROMs, latches, the Super-OS/9 board. |
| `keyboard.h` | PET keyboard matrix and control names. |
| `media.cpp/.h` | PET cassette and media image handling. |
| `firmware.inc` | Firmware declarations and ROM identities. |
| `tests/` | Catch2 PET boot, media and determinism tests. |

The core uses M6502, M6809, the dual disk drives (`cbm_dual`), MOS 6551, MOS 6702, PIA 6821, VIA 6522, 6845 CRTC, CRT monitor, CBM tape and tape-format devices and the
band-limited synth from `src/devices/`.
