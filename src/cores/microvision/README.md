# Microvision

Milton Bradley's console of 1979, the first handheld one with cartridges. The console holds a display, buttons, a knob and a
buzzer; the processor is in the cartridge.

| File | Contents |
|---|---|
| `microvision.h`, `microvision.cpp` | The machine: the wiring of both processors, the knob, the slow liquid crystal, and the factory |
| `cartridges.h`, `cartridges.cpp` | The known cartridges by SHA-1: their processor, clock, output order, knob and buttons |
| `microvision_debug.h` | The debugger over whichever processor the cartridge has |

Ported from MAME's `src/mame/miltonbradley/microvision.cpp` (BSD-3-Clause; Wilbert Pol, hap): the wiring and the knob's times.
The processors are `devices/cpu/tms1000` and `devices/cpu/mcs48`, the display's driver `devices/video/hlcd0488`. How it all
works, and what is open: `docs/microvision.md`.

Tests: `tests/microvision_tests.cpp` with real cartridges, which are local, and `tests/roms/microvision` with our own.
