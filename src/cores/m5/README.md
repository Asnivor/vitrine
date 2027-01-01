<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sord M5

The M5 core covers the Sord M5 and the FD-5 disk interface. See [`docs/m5.md`](../../../docs/m5.md) for
models, hardware, firmware, settings, media, tests and open items.

## Where it comes from

The top-level M5 files name no upstream origin and are Vitrine's own GPL-3.0-or-later source.

| File | What it holds |
|---|---|
| `m5.cpp/.h` | Core factory, M5 machine state, bus/ports, controllers and media. |
| `brno.cpp/.h` | The Brno memory map, WD2797 disks, 8251 serial and idle 8255 PPI. |
| `keyboard.cpp/.h` | M5 keyboard matrix and on-screen keyboard controls. |
| `m5_tape.cpp/.h` | Sord M5 tape reader, writer and cassette blocks. |
| `tests/` | Catch2 boot, tape, FD-5 disk and determinism tests. |

The core uses Z80, 8255 PPI, Z80 CTC, SN76489, TMS9918, tape deck/formats, μPD765, floppy drives and disk
format/analysis devices from `src/devices/`.
