<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Dragon and Tandy CoCo

The Dragon core covers the Dragon 32, Dragon 64, Tandy CoCo and CoCo 3 models, the Dragon 64's relatives (the Dragon
200s, the Tano Dragon, the Professional) and the CoCo's Brazilian and Mexican clones. See
[`docs/dragon.md`](../../../docs/dragon.md) for machines, hardware, settings, media, firmware, tests and open
items.

## Where it comes from

The keyboard and machine files derive their matrices and behaviour from XRoar and MAME, including the MAME
GIME. Their source headers state GPL-3.0-or-later or BSD-3-Clause for the derived portions, with Vitrine
modifications under GPL-3.0-or-later. The XRoar, MAME GIME and CoCo rows are in `THIRD-PARTY-NOTICES.md`;
remaining top-level code is Vitrine's own.

| File | What it holds |
|---|---|
| `dragon.cpp/.h` | Core factory, settings, controllers, media and model services. |
| `keyboard.cpp/.h` | Dragon/CoCo keyboard matrices and on-screen key controls. |
| `machine.cpp/.h` | MC6809/banking frame implementation, SAM/VDG/GIME and peripheral wiring. |
| `tests/` | Catch2 boot, media, CoCo 3 and relatives' tests. |

The shared devices include M6809, PIA 6821, AY-3-8912 (the Professional's), MOS 6551, MC6883 SAM, WD1772, floppy drives, tape deck/formats,
GIME, MC6847, serial printer, TV decoder and band-limited synth components from `src/devices/`.
