# Select-A-Game

Entex's tabletop console of 1981. The console holds a fluorescent display, two sets of seven buttons, three switches and a
loudspeaker; the processor is in the cartridge.

| File | Contents |
|---|---|
| `selectagame.h`, `selectagame.cpp` | The machine: the wiring of both processors, the cartridge's files, and the factory |
| `case.h`, `case.cpp` | The case, the display's lamps and digits, the buttons and the switches as tables |
| `debug.h` | The debugger over whichever processor the cartridge has |

Ported from MAME's `src/mame/entex/sag.cpp` (BSD-3-Clause; hap): the wiring, the clocks and the buttons' lines. The lights are
where its layout `sag.lay` (CC0) has them. The processors are `devices/cpu/hmcs40` and `devices/cpu/tms1000`, the case and its
lights `cores/handhelds`. How it all works, and what is open: `docs/selectagame.md`.

Tests: `tests/selectagame_tests.cpp` with real cartridges, which are local, and `tests/roms/selectagame` with our own.
