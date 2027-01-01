<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Exelvision EXL 100 and Exeltel

The EXL 100 core covers the EXL 100 and Exeltel. See [`docs/exl100.md`](../../../docs/exl100.md) for the
models, hardware, firmware, settings, media, tests and open items.

## Where it comes from

MAME's Exelvision driver supplies the machine/key/memory behaviour and is GPL-2.0-or-later in the source
headers and `THIRD-PARTY-NOTICES.md`. EXL100_MiSTer supplies the rebuilt TMS7042 firmware and timing/paging
facts and is GPL-3.0-or-later. The remaining top-level files name no origin and are Vitrine's own.

| File | What it holds |
|---|---|
| `exl100.cpp/.h` | Core factory, settings, models, controllers and media/services. |
| `cassette.cpp/.h`, `k7_format.cpp/.h` | K7 cassette media, block parsing and native write-back. |
| `disk_unit.cpp/.h` | The Exeldisk: its ports, memory and drives. |
| `exelmemoire.cpp/.h` | The Exelmemoire: its battery-backed memory, its ROM and the slot for what is in it. |
| `keyboard.cpp/.h` | EXL 100/Exeltel matrix and on-screen keyboard controls. |
| `machine.cpp/.h` | TMS7000 CPUs, memory/I/O paging, ports and frame state. |
| `tms7042.cpp/.h` | Rebuilt I/O CPU firmware image and entry data. |
| `tests/` | Catch2 boot, media, cassette and determinism tests. |

The core uses TMS7000, TMS5220, TMS3556, tape deck/formats and the band-limited synth from `src/devices/`.
