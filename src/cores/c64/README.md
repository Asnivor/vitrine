<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Commodore 64

The C64 and C64C, NTSC and PAL, and the MAX Machine. The design, decisions and status are in
[docs/c64.md](../../../docs/c64.md).

- `machine.*`: the board.
  - The 6510 (`devices/cpu/m6502` with its I/O port);
  - the PLA's banking;
  - RAM and colour RAM;
  - the VIC-II (`devices/video/vic2`) and the two CIAs (`devices/io/cia6526`);
  - the SID (`devices/sound/sid`), clocked when touched and at the frame's end;
  - the datasette (the shared deck: FLAG, the sense line, the motor);
  - the keyboard matrix and joystick ports.

  Each cycle: the CIAs, then the VIC-II's Phi1, then the CPU's Phi2. RDY comes from BA, and there is no
  CPU access while the VIC has the bus.
- `keyboard.h`: the keys, with BizHawk's C64Hawk control names (verbatim, in its order) and their matrix
  positions.
- `cartridge.*`: the expansion port's cartridge: CRT files, the types' banking at I/O 1 and 2, the EXROM and GAME
  lines for the PLA (from VICE's CRT documentation and the cartridges' own; Vitrine's own code).
- `freezer.cpp`: the freezers' part of the cartridge: the Action Replay and the Final Cartridge III, their Freeze
  button (NMI, then Ultimax), the Action Replay's RAM. Derived from VICE's freezer sources (the file's head lists
  them).
- `reu.*`: a RAM Expansion Unit (1700, 1764, 1750 and larger): the 8726 REC's registers at `$DF00` and its DMA, a
  byte a cycle, timed against a real C64's measurements. Derived from VICE's `src/c64/cart/reu.c`.
- `georam.*`: a GeoRAM: a 256-byte window at `$DE00` paged by `$DFFE`/`$DFFF`. Derived from VICE's
  `src/c64/cart/georam.c`.
- `tape_media.*`: what the tape slot plays: a TAP's pulses, or a PRG, P00 or T64 saved as the KERNAL saves it.
- `c64.*`: the core.
  - Sync settings: the model, the ROM set (Commodore's, or MEGA65's Open ROMs, which ship in
    `firmware/c64`), the SID's chip and analogue settings.
  - Settings: the monitor or TV, the signal, the green screen, the 1702's hold controls.
  - The controller (with the datasette's keys); the picture through the monitor's decoder and timebases; the
    SID's sound; the tape slot and the tape panel.
- `tests/c64_cart_tests.cpp`: built cartridges: autostart, Ocean banking, Ultimax, a state; the Action Replay and
  Final Cartridge III from local images (skipped without them).
- `tests/c64_max_tests.cpp`: the MAX Machine: its map, a cartridge's RAM, the MultiMAX's banks, a state; MAX BASIC and
  games from local images (skipped without them).
- `tests/c64_expansion_tests.cpp`: the GeoRAM's window and the REU's transfers on a bus of their own.
- `tests/c64_testprogs_tests.cpp`: VICE's test programs (hidden: `[.testprogs]`, `[.c64-record]`).
- `tests/c64_tape_tests.cpp`: a PRG and a TAP LOAD through the KERNAL (the Open ROMs' and Commodore's) and RUN.
- `tests/c64_boot_tests.cpp`:
  - every model boots to READY. on the Open ROMs;
  - the original NTSC C64 boots to Commodore's banner (local ROMs);
  - the frame rate;
  - savestate determinism.

Written for Vitrine, but for the REU, GeoRAM and freezers (above); the devices it uses name their sources (VirtualC64,
VICE) in their own READMEs.
