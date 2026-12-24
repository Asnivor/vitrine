# Epson PX-8

Epson's CP/M laptop of 1984. What the core does, how it was checked and what is open is in [`docs/px8.md`](../../../docs/px8.md).

| File | Contents |
|---|---|
| `px8.h/.cpp` | The machine: the gate array, memory, interrupts, capsule slots, power, settings and the factory |
| `slave.h/.cpp` | What the HD6303 does: the display, the ROM capsules, the loudspeaker, the printer and the messages to disk drives |
| `sub_cpu.h/.cpp` | What the uPD7508 does: the keyboard, the clock, the batteries and the power |
| `keyboard.h/.cpp` | The keys and their contacts |
| `tests/` | `[px8]`; those marked `[local]` need the firmware |

The programs of the two helpers were never dumped, so their commands are carried out by our code. They are MAME's (`px8.cpp`,
`px8_m.cpp`, GPL-2.0-or-later) with what the main ROM shows: the power switch, the disk messages, the tone. The drives are
[`cores/shared/epson_drives`](../shared/epson_drives.h).
