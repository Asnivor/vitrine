# Sprinter

The Peters Plus Sprinter Sp2000. What it does, how it was checked and what is open is in
[`docs/sprinter.md`](../../../docs/sprinter.md).

| File | Contents |
|---|---|
| `sprinter.h/.cpp` | The machine: memory, the port table, interrupts, the accelerator's accesses, media, settings and the factory |
| `video.h/.cpp` | The picture: squares of dots and characters, palettes, where the interrupts are |
| `accelerator.h` | Which opcodes set the accelerator, and its buffer |
| `covox_blaster.h/.cpp` | The 16-bit sound and its buffer |
| `clock_ram.h` | The DS12887A |
| `input.h/.cpp` | The Spectrum's keys on the PC's keyboard, the joypads, the Kempston mouse |
| `drives.h/.cpp` | Floppy formats, the hard disks and the CD-ROM's disc |
| `tests/` | `[sprinter]`; most need the firmware |

Ported from MAME's driver (`src/mame/sinclair/sprinter.cpp`, BSD-3-Clause, Andrei I. Holub).
