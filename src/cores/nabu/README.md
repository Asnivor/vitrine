# NABU Personal Computer

The Canadian home computer of 1982 that had its programs from a cable TV network. What it does, how it was checked and
what is open is in [`docs/nabu.md`](../../../docs/nabu.md).

| File | Contents |
|---|---|
| `nabu.h/.cpp` | The machine: memory, ports, interrupts, the floppy unit, settings and the factory |
| `hard_disk_card.h` | The hard disk's card: the WD1000's registers and its number |
| `keyboard.h/.cpp` | The keyboard with its own 6803, the joysticks and paddles in it, the matrix and the rows |
| `network_adapter.h/.cpp` | The network's adapter, answered from a file, and the packets of a cycle |
| `tests/` | `[nabu]`; most need the firmware and local media |

The picture is `src/devices/video/tms9918`, the disks' images `src/devices/storage/floppy/formats/nabu`.

The wiring and the adapter's commands follow the machine's ROMs, MAME's drivers (BSD-3-Clause, Brian Johnson) and nabud
(BSD, Jason Thorpe). Only the disk format and the hard disk card's ports were ported.
