<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# NEC PC-6001

The PC-6001 core covers PC-6001-era NEC models and media. See
[`docs/pc6001.md`](../../../docs/pc6001.md) for machines, settings, firmware, media, tests and open items.

## Where it comes from

MAME supplies the PC-6001 memory map, video/keyboard behaviour and NEC cassette timing. These are BSD-3-Clause
in the source headers and `THIRD-PARTY-NOTICES.md`. The remaining top-level files name no origin and are
Vitrine's own.

| File | What it holds |
|---|---|
| `pc6001.cpp/.h` | Core, model and memory/I/O implementation plus media/services. |
| `cassette.cpp/.h` | MAME-derived NEC cassette carrier and baud handling. |
| `firmware.inc` | Firmware declarations and identities included by the core. |
| `tests/` | Catch2 boot, media and determinism tests. |

The core uses Z80, i8048/MCS-48, 8255 PPI, AY-3-8910, YM2203, μPD7752, tape and D88/disk devices, PC-80S31
drives, MC6847 and the CRT monitor from `src/devices/`.
