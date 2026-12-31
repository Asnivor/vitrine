<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Game Boy Advance

Nintendo's Game Boy Advance of 2001. The console itself is NanoBoyAdvance, kept with our changes in
[`nanoboyadvance/`](nanoboyadvance/README.md).

| File | What it is |
|---|---|
| `gba.*` | the core: joins NanoBoyAdvance to Vitrine: settings, controls, picture, sound, states |
| `cartridge.*` | what a cartridge has besides its ROM: saves, a clock, sensors |
| `debug.h` | the debugger's view of the processor |

It is built from these parts of `src/devices/`: [`cpu/arm`](../../devices/cpu/arm).

What is emulated, how it was checked and what is open is in [`docs/gba.md`](../../../docs/gba.md). `tests/` holds its
tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/gba`](../../../tests/roms/gba).
