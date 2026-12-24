# Sony SMC-777

Sony's home computers of 1983 with a disk drive in the case, the SMC-777 and SMC-777C. What it does, how it was checked and what is open is in
[`docs/smc777.md`](../../../docs/smc777.md).

| File | Contents |
|---|---|
| `smc777.h/.cpp` | The machine: memory, ports, disks, sound, tape, printer, settings and the factory |
| `video.h/.cpp` | The CRTC's text and graphics, and the palette board |
| `keyboard.h/.cpp` | The keyboard's processor as the ports show it, its codes and rows |
| `tests/` | `[smc777]`; those marked "(local)" need the firmware |

The ports and the keyboard's commands follow MAME's SMC-777 driver (BSD-3-Clause) and the machine's I/O map. No code was taken.
