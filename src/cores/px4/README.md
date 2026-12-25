# Epson PX-4 and PX-4+

Epson's smaller CP/M portable of 1985. What the core does, how it was checked and what is open is in
[`docs/px4.md`](../../../docs/px4.md).

| File | Contents |
|---|---|
| `px4.h/.cpp` | The machine: the gate arrays, memory, capsules, interrupts, the display, the RAM disk, settings and the factory |
| `serial_unit.h/.cpp` | The serial unit in the gate array, by whole characters |
| `tests/` | `[px4]`; those marked `[local]` need the firmware |

The registers are MAME's (`px4.cpp`, GPL-2.0-or-later). In [`cores/shared`](../shared), some with the PX-8: `epson_sub_cpu` (the
uPD7508), `epson_keyboard`, `epson_drives` (the disk drives) and `epson_drive_line` (their protocol, byte by byte).
