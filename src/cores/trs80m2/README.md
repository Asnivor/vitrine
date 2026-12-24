# The TRS-80 Model II core

Tandy's TRS-80 Model II and Model 12. The machine, its firmware, controls, settings, media and tests are in
[`docs/trs80m2.md`](../../../docs/trs80m2.md). Written for Vitrine, on the shared parts of `cores/shared`; how the
boards are wired was read from MAME's `trs80m2` driver (BSD-3-Clause, Curt Coder), of which no code is here.

- `trs80m2.cpp` — the machine: memory pages, ports, the DMA, interrupts, the picture and the settings.
- `keyboard.cpp` — the keyboard, which sends characters, and its on-screen rows.
