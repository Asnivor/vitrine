# Robotron Z 9001, KC 85/1 and KC 87

The home computers from VEB Robotron-Meßelektronik "Otto Schön" Dresden. What the core does, how it was checked and
what is open is in [`docs/kc87.md`](../../../docs/kc87.md).

| File | Contents |
|---|---|
| `kc87.h/.cpp` | The machine: memory and its modules, CTC, PIOs and their interrupt chain, sound, tape, settings and the factory |
| `video.h/.cpp` | The picture: text, the colour card, soft characters and the two graphics boards, and the CPU's waits for them |
| `keyboard.h/.cpp` | The 8 x 8 matrix as both PIO ports see it, the joysticks, the on-screen keys and the host's keys |
| `floppy.h/.cpp` | Robotron's floppy module: a U8272 (uPD765), its control register and two drives |
| `plotter.h/.cpp` | The XY 4131 plotter: the user port's steps as HP-GL |
| `tests/` | `[kc87]`; those marked `(local)` need the firmware |

It is our own code, written from the machine's schematics and the commented listing of its operating system. JKCEMU
(GPL-3.0-or-later) was read for the boards that have no schematics to hand. Its tape files are read by
[`devices/storage/tape/formats/kc_cas`](../../devices/storage/tape/formats/kc_cas/README.md).
