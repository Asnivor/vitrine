# Primo

The Hungarian home computers of Microkey, 1984 to 1986: the A, B and colour C series. What they do, how they were checked
and what is open is in [`docs/primo.md`](../../../docs/primo.md).

| File | Contents |
|---|---|
| `primo.h/.cpp` | The machine: memory and its shared RAM, ports, NMI, picture, sound, media, settings and the factory |
| `keyboard.h/.cpp` | The two keyboards: the A series' touch plate and the B series' keys |
| `joystick.h/.cpp` | The B series' adapter for two joysticks |
| `colour_adapter.h/.cpp` | The colour adapter of the C-64, at the level of its description |
| `tape_files.h/.cpp` | `.ptp` and `.pri` recordings, and the signal the ROM writes for them |
| `devices/storage/snapshot/primo` | `.pss` snapshots and `.pp` programs |
| `tests/` | `[primo]`; most need the firmware |

Written from the manufacturer's own hardware description and schematic, the colour adapter's description and the ROMs'
code. MAME's Primo driver (BSD-3-Clause) documents the file formats and the key matrix. No code was taken from it.
