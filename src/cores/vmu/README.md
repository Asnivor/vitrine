<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Visual Memory

Sega's Visual Memory of 1998: the Dreamcast's memory card, with a display, a buzzer and keys.

| File | What it is |
|---|---|
| `vmu.*` | the whole machine round its one chip: the display, the keys, the files in the flash memory |
| `.vmi` | an import header beside a `.vms` resource |

It is built from these parts of `src/devices/`: [`soc/lc8670`](../../devices/soc/lc8670),
[`storage/memory_card/vmu`](../../devices/storage/memory_card/vmu).

What is emulated, how it was checked and what is open is in [`docs/vmu.md`](../../../docs/vmu.md). `tests/` holds its
tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/vmu`](../../../tests/roms/vmu).
