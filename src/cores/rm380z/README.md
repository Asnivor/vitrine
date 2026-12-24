# Research Machines 380Z

The British school computer of 1978, with COS 3.4 or 4.0. What it does, how it was checked and what is open is in
[`docs/rm380z.md`](../../../docs/rm380z.md).

| File | Contents |
|---|---|
| `rm380z.h/.cpp` | The machine: memory, ports, the disks' motors, cassette, settings and the factory |
| `video.h/.cpp` | The two text boards and the graphics board |
| `keyboard.h/.cpp` | The rows, and the encoder that turns keys into characters |
| `tests/` | `[rm380z]`; most need the firmware and local disks |

The disks' format is in `src/devices/storage/floppy/formats/cpm/`, the drives in `src/cores/shared/flux_station.h`.

The wiring follows the maker's manuals, the ROMs and MAME's driver (BSD-3-Clause, Wilbert Pol, Gabriele D'Antona and
Robin Sergeant). No code was taken from it.
