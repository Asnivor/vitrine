# PMD 85

The Czechoslovak school computer of 1985, its later models, the Didaktik Alfa and the MAŤO. What it does, how it was
checked and what is open is in [`docs/pmd85.md`](../../../docs/pmd85.md).

| File | Contents |
|---|---|
| `pmd85.h/.cpp` | The machine: machine cycles, ports, sound, ROM modules, joysticks, media, settings and the factory |
| `memory.h/.cpp` | The four memory maps and the 256K expansion |
| `video.h/.cpp` | The picture, with its three displays, drawn as the beam goes |
| `keyboard.h/.cpp` | The four keyboards |
| `tape_modem.h/.cpp` | The 8251 with the tape's phase encoder and decoder |
| `tests/` | `[pmd85]`; most need the firmware |

The wiring follows MAME's driver (BSD-3-Clause) and GPMD85Emulator (MIT). No code was taken from either.
