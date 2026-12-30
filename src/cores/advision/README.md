# Adventure Vision

Entex's tabletop console of 1982: a column of forty lights, a turning mirror, an 8048 and a COP411L.

| File | Contents |
|---|---|
| `advision.h`, `advision.cpp` | The machine: the program's two halves, the RAM, the controls, and the factory |
| `mirror.h` | The lights' latches and the mirror, which make the picture |
| `sound.h` | The sound processor and its pins |

Ported from MAME's `src/mame/entex/advision.cpp` (BSD-3-Clause; Dan Boris, hap). The processors are `devices/cpu/mcs48` and
`devices/cpu/cop400`. How it all works, and what is open: `docs/advision.md`.

Tests: `tests/advision_tests.cpp`, partly with real cartridges, which are local, and `tests/roms/advision` with our own programs.
