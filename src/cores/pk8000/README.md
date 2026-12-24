# PK8000 (Vesta, Hobby)

Penza's home computer of 1987. What it does, how it was checked and what is open is in
[`docs/pk8000.md`](../../../docs/pk8000.md).

| File | Contents |
|---|---|
| `pk8000.h/.cpp` | The machine: memory, ports, the tape, the disk interface, settings and the factory |
| `picture.h/.cpp` | The picture's four modes, drawn up to the dot at which a register changes |
| `waits.h/.cpp` | How long each instruction waits for the picture |
| `ide_card.h/.cpp` | The drive interface for ATA drives and CompactFlash cards, and its slot |
| `keyboard.h/.cpp` | The matrix, the rows and the bindings |
| `tests/` | `[pk8000]`; most need the firmware and local media |

`waits.cpp` is ported from Emu80 v4 (GPL-3.0-or-later, Viktor Pykhonin), whose author measured them. The rest is our own,
after the machine's ROMs, Emu80 and MAME's driver (BSD-3-Clause, Miodrag Milanovic).
