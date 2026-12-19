<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Coleco ADAM

The ADAM core covers the Coleco ADAM computer and its ColecoVision cartridge mode. See
[`docs/adam.md`](../../../docs/adam.md) for the machine, settings, media, firmware, tests and open items.

## Where it comes from

The core is ported from MAME's ADAM driver and formats. MAME is BSD-3-Clause; `adam.cpp` also derives its bus
behaviour from `src/mame/coleco/adam.cpp`, `adam.h`, the ADAMnet devices and the ADAM cassette/disk formats.
`keyboard.cpp` derives the ADAMnet keyboard matrix and legends from MAME, and `disk.cpp` derives the `.dsk`
geometries from MAME's `adam_dsk.cpp`. These rows and licences are in `THIRD-PARTY-NOTICES.md`. The remaining
ADAM code is Vitrine's own.

| File | What it holds |
|---|---|
| `adam.cpp/.h` | Core factory, settings, controller definition, ADAM/ColecoVision machine state and services. |
| `disk.cpp/.h` | ADAM disk-image handling and MAME-derived `.dsk` geometry data. |
| `firmware.cpp/.h` | Declared firmware chips and SHA-1 identities. |
| `keyboard.cpp/.h` | ADAM keyboard/controller matrices and on-screen keyboard bindings. |
| `tests/` | Catch2 ADAM boot, media and determinism tests. |

The core uses the Z80 and SN76489, the TMS9918, the ADAMnet bus, the band-limited synth, MFM disk media and
floppy format/analysis devices from `src/devices/`.
