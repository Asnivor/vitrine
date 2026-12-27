<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Microbee

The Microbee core covers the Microbee PC85, 56K and 128K families. See
[`docs/microbee.md`](../../../docs/microbee.md) for machines, settings, media, firmware, tests and open items.

## Where it comes from

The MAME-derived Microbee machine, keyboard and cassette files are BSD-3-Clause in their source headers and
carry Robbbert's copyright. The MAME Microbee and `.tap` row is in `THIRD-PARTY-NOTICES.md`; the disk and
wrapper files with no upstream line are Vitrine's own.

| File | What it holds |
|---|---|
| `microbee.cpp/.h` | Core and machine implementation: Z80, model memory maps and media/services. |
| `keyboard.cpp/.h` | MAME-derived keyboard matrix and key legends. |
| `microbee_tape.cpp/.h` | MAME-derived Microbee tape reader/writer. |
| `disk.cpp/.h` | Microbee disk-image geometry and MFM media handling. |
| `tests/` | Catch2 boot, tape/disk and determinism tests. |

The shared devices include Z80, Z80 PIO, MC146818 RTC, Wd1772 (as a WD1793), floppy drives, SY6545 CRTC, disk/tape formats
and the band-limited synth from `src/devices/`.
