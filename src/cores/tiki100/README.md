# Tiki 100

Norway's school computer of 1984, also as the Kontiki 100. What it does, how it was checked and what is open is in
[`docs/tiki100.md`](../../../docs/tiki100.md).

| File | Contents |
|---|---|
| `tiki100.h/.cpp` | The machine: memory, ports, the chain of interrupts, disks, settings and the factory |
| `video.h/.cpp` | The picture: its modes, palette and scroll |
| `keyboard.h/.cpp` | The matrix, the rows and the legends |
| `tests/` | `[tiki100]`; most need the firmware and local disks |

The disks' formats are in `src/devices/storage/floppy/formats/cpm/`, the drives in `src/cores/shared/flux_station.h`.

The wiring follows the technical handbook and MAME's driver (BSD-3-Clause, Curt Coder and Frode van der Meeren). No code
was taken from it.
