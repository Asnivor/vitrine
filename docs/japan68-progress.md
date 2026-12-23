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

## 2026-12-23, evening

- merge/night merged; the media tool lists the files of the JR-100, Basic Master Jr and Level 3 tapes.
- JR-200: a Python model of the machine boots its BASIC, types, saves and loads `.cjr` files; the core is next. Facts: a tape's
  first header is always at 600 baud, its byte 17 gives the speed of the rest (0: 2400); C807 bit 6 high runs the motor;
  bytes go out lowest bit first; each access to the main RAM costs the CPU a cycle more (kameli.net).

### Paused on 2026-12-23; the next step

Waiting for the build of 04c951e (three cores, their tapes, the media tool). Then:

1. Fix what the build finds; look at the dumped pictures and sound of the three cores.
2. JR-200: nothing of the core is written yet. First see that the games run in the Python model (`sim/f200.py` in the
   scratch folder reads a folder's `.cjr` files through the ROM's own byte reader). Vortex shows its title and then waits
   for its last file: find out why. Then `src/devices/io/mn1271`, the `.cjr` format with its media entry and file list, and
   `src/cores/jr200` (models `jr200`, `jr200u`).
3. JR-200 facts, from the ROM, the JR-200U's manual (archive.org `jr200umanual`, page 10 has the keyboard) and
   kameli.net: CTRL with a key types a BASIC word and a space, or does CLS, HOME, L.INS, CANCEL, BREAK, HCOPY; a joystick
   byte is FFh less 1 up, 2 down, 4 left, 8 right, 16 and 32 the buttons; STICK takes about a quarter of a frame; a LOAD
   needs over 1.8 seconds of leader; reading CA00h gives the attribute being shown. The width of the picture in the
   line (the dot clock) is not known yet.
4. The three cores' documents, firmware and audit rows, notices and launcher cards; then the S1; then
   `docs/remaining-machines.md`, and this file goes.
