<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# NEC PC-8001 and PC-8801

The PC-88 core covers the NEC PC-8001 and PC-8801 families. See
[`docs/pc88.md`](../../../docs/pc88.md) for models, settings, firmware, media, hardware, tests and open items.

## Where it comes from

MAME supplies PC-8001/8801 memory maps, graphics, keyboard, cassette and video timing. The derived files carry
BSD-3-Clause notices and are listed in `THIRD-PARTY-NOTICES.md`. Vitrine firmware declarations and remaining
top-level wrappers are Vitrine's own.

| File | What it holds |
|---|---|
| `pc88.cpp/.h` | Core, model, memory/I/O and media/services implementation. |
| `cassette.cpp/.h` | MAME-derived NEC cassette carrier handling. |
| `firmware.cpp/.h` | BIOS and option-ROM firmware declarations. |
| `keyboard.cpp/.h` | MAME-derived direct keyboard matrix. |
| `video.cpp/.h` | NEC bitmap modes and palette/UPD3301 integration. |
| `tests/` | Catch2 boot, media and timing tests. |

The core uses Z80, i8257, μPD1990A, YM2203, tape deck/PC-88 tape formats, D88/disk devices, PC-80S31 drives,
UPD3301 and the CRT monitor from `src/devices/`.
