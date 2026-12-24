# Sanyo PHC-25

Sanyo's home computer of 1982, in its European and Japanese versions. What it does, how it was checked and what is open is in
[`docs/phc25.md`](../../../docs/phc25.md).

| File | Contents |
|---|---|
| `phc25.h/.cpp` | The machine: memory, ports, the PSG-01 add-on, tape, printer, settings and the factory |
| `video.h/.cpp` | The MC6847 with the machine's memory and character ROM |
| `keyboard.h/.cpp` | The matrix, its rows and the two joysticks |
| `tests/` | `[phc25]`; those marked "(local)" need the firmware |

The maps and ports follow MAME's PHC-25 driver (BSD-3-Clause); the times are from the machine's ROMs. No code was taken. The tape
files are `src/devices/storage/tape/formats/phc_tape/`'s.
