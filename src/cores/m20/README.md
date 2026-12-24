# Olivetti M20 (`m20`)

`docs/m20.md` says how the machine works, what is measured and what is estimated.

| File | What it is |
|---|---|
| `m20.cpp` | The machine: memory, ports, time, interrupts, media, debugging, settings, firmware, the factory |
| `memory_map.h`, `.cpp` | Where the address PROMs send each block of 16K, for every size of memory |
| `video.h`, `.cpp` | The 6845 and the picture |
| `keyboard.h`, `.cpp` | The keyboard with its buzzer, and its layout for the screen |
| `floppy_unit.h`, `.cpp` | The FD1797, its latch and the two drives |
| `printer_port.h`, `.cpp` | The 8255 and a printer |
| `card8086.h` | The APB 1086: the 8086 card for MS-DOS and CP/M-86 |

Ported from MAME's `src/mame/olivetti/m20.cpp` (Christian Grossler), `m20_kbd.cpp` (Carl, Vas Crabb) and `m20_8086.cpp` (Carl),
BSD-3-Clause, with Olivetti's hardware manual. The processor is `src/devices/cpu/z8000`.

`tests/m20_board_tests.cpp` needs nothing; `tests/m20_tests.cpp` needs the ROMs and disks in `tests/data/local`.
