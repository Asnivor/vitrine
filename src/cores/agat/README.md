<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Agat

The Soviet Union's first mass-produced personal computer: the Agat-7 of 1984 and the Agat-9 of 1986. What it does, how it
was checked and what is open is in [`docs/agat.md`](../../../docs/agat.md).

| File | Contents |
|---|---|
| `agat.h/.cpp` | The machine: memory maps, switches, slots, interrupts, sound, tape, settings and the factory |
| `video.h/.cpp` | The display controller of either model, with the Agat-9's Apple II modes |
| `disks.h/.cpp` | The two disk controllers and the slots, which take disks of either size |
| `keyboard.h/.cpp` | The keyboard, which sends codes, in its real rows |
| `tests/` | `[agat]`; they need the firmware |

The 140K controller is the Apple II's `Disk2` without its sequencer PROM (the Agat's card has its own, not decoded here),
the 840K one `devices/storage/floppy/controllers/agat840`. The hardware follows the machine's documents on agatcomp.ru and
MAME's drivers (BSD-3-Clause), checked against what the ROMs do. No code was taken from them.
