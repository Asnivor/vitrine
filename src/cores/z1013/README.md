# Robotron Z 1013

The single-board computer from VEB Robotron-Elektronik Riesa. What it does, how it was checked and what is open is
in [`docs/z1013.md`](../../../docs/z1013.md).

| File | Contents |
|---|---|
| `z1013.h/.cpp` | The machine: memory, PIO, picture, sound, media, settings and the factory |
| `keyboard.h/.cpp` | The keyboards: the foil keyboard, the K7659, K7652, K7669 and S 6009, and how the monitors read them |
| `headersave.h/.cpp` | the monitor's tape signal, made from a program (`devices/storage/program/headersave` reads the files) |
| `tests/` | `[z1013]`; those marked `(local)` need the firmware |

It is our own code, written from the machine's schematics and the monitors' listings. MAME's `z1013.cpp`
(BSD-3-Clause) was read for the firmware set and the keyboard variants.
