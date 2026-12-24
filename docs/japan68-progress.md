# Japan's 6800 and 6809 machines: progress

A working file of the branch `cl/japan68`, removed when the work is finished.

Machines: Hitachi Basic Master Jr (`basicmaster`), Level 3 and S1; National JR-100 (`jr100`) and JR-200 (`jr200`).

| Step | State |
|---|---|
| Shared files from other branches (`m6801`, `m6800_debug.h` from cl/usgames; `cpu_debug.h`, `m6809_debug.h`, `flux_station` from cl/oddities) | in, unchanged but for the MB8861's instructions |
| Tape formats `bmjr_tape`, `jr100_prg`, `fsk_writer.h` | written; first build asked for |
| Basic Master Jr | core written with its tests and frontend parts; first build asked for |
| JR-100 | the same |
| Level 3 (`bml3`) | core written with its tests, tape format, MP-1802 disks and frontend parts; proved first on a Python model |
| JR-200 | core written with its tests, tape format and frontend parts; proved first on a Python model |
| S1 (`bml3`, model `mbs1`) | board, picture, `.l3b` and `.l3c` tapes, tests, documents and card written; proved first on a Python model |

## Found by running the ROMs

- Basic Master Jr: 754,560 Hz is 48 cycles x 262 lines x 60 Hz. EE20h read starts the tape, EE00h stops it. The
  monitor's G steps one instruction through EF40h's trace NMI to set its breakpoints, so it needs that NMI. An address is
  ended with SPACE: RETURN gives up.
- JR-100: a tape bit is 8 half bits of the VIA's shift register under timer 2 (190 cycles each). MLOAD then
  `A=USR($300)` starts a machine code program.

## 2026-12-23, evening

- merge/night merged; the media tool lists the files of the JR-100, Basic Master Jr and Level 3 tapes.
- JR-200: a Python model of the machine boots its BASIC, types, saves and loads `.cjr` files; the core is next. Facts: a tape's
  first header is always at 600 baud, its byte 17 gives the speed of the rest (0: 2400); C807 bit 6 high runs the motor;
  bytes go out lowest bit first; each access to the main RAM costs the CPU a cycle more (kameli.net).

## 2026-12-24

- merge/night merged up to c675312.
- JR-200: core, `devices/io/mn1271`, `.cjr` tapes, media list, typing, shelf and tests written; not compiled yet. The Python
  model loads eleven programs through the tape's signal. Found: some games (TMQ's) start by timer E's interrupt in the
  pause between two blocks, so only a byte's bits are hurried, never the leaders; a later file needs 4 seconds of leader.

- The S1 is written, and all documents, notices and cards of the five machines. merge/night merged up to acf8cf0. Build
  asked for at 68de510.

- First build at c912f90: 286 passed, 11 failed. All were looked into with `vitrine-cli` and mended; real software of
  every medium runs on each machine. The cards of the MB-6880 went: its case is another.

Next: read the second build; look at Mario Bros. Special and Princess Tomato again (dots under black text, the planes from
B4000); the whole suite and a debug build; and this file goes.
