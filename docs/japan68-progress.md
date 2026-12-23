# Japan's 6800 and 6809 machines: progress

A working file of the branch `cl/japan68`, removed when the work is finished.

Machines: Hitachi Basic Master Jr (`basicmaster`), Level 3 and S1; National JR-100 (`jr100`) and JR-200 (`jr200`).

| Step | State |
|---|---|
| Shared files from other branches (`m6801`, `m6800_debug.h` from cl/usgames; `cpu_debug.h`, `m6809_debug.h`, `flux_station` from cl/oddities) | in, unchanged but for the MB8861's instructions |
| Tape formats `bmjr_tape`, `jr100_prg`, `fsk_writer.h` | written; first build asked for |
| Basic Master Jr | core written with its tests and frontend parts; first build asked for; documents and card to do |
| JR-100 | the same |
| Level 3 (`bml3`) | core written with its tests, tape format, MP-1802 disks and frontend parts; proved first on a Python model; documents and card to do |
| S1, JR-200 | read about only |

## Found by running the ROMs

- Basic Master Jr: 754,560 Hz is 48 cycles x 262 lines x 60 Hz. EE20h read starts the tape, EE00h stops it. The
  monitor's G steps one instruction through EF40h's trace NMI to set its breakpoints, so it needs that NMI. An address is
  ended with SPACE: RETURN gives up.
- JR-100: a tape bit is 8 half bits of the VIA's shift register under timer 2 (190 cycles each). MLOAD then
  `A=USR($300)` starts a machine code program.
