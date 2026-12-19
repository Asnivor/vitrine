<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Texas Instruments TI-99/4A

The TI-99 core covers the TI-99/4A console, cartridge and cassette/disk peripherals. See
[`docs/ti99.md`](../../../docs/ti99.md) for models, firmware, media, settings, tests and open items.

## Where it comes from

The top-level TI-99 files name no upstream origin and are Vitrine's own GPL-3.0-or-later source. Shared
TMS9918, SN76489 and TMS5220 devices retain their own notices and rows in `THIRD-PARTY-NOTICES.md`.

| File | What it holds |
|---|---|
| `ti99.cpp/.h` | Core factory, settings, controllers, cartridge/cassette/disk media and services. |
| `console.cpp/.h` | TI-99/4A CPU/bus/memory and peripheral state. |
| `cartridge.cpp/.h` | Cartridge image and bank handling. |
| `cassette.cpp/.h` | Cassette deck integration and tape format handling. |
| `disk.cpp/.h` | TI disk controller and FM/MFM media handling. |
| `tests/` | Catch2 TI-99/4A boot, media and determinism tests. |

The core uses TMS9900, TMS9918, SN76489, TMS5220, tape deck/formats and floppy FM/MFM media plus WD1772
controllers from `src/devices/`.
