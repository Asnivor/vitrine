<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Commodore VIC-20

The VIC-20 (PAL and NTSC) and Japan's VIC-1001, with the memory expansions. The design, decisions and status are in
[docs/vic20.md](../../../docs/vic20.md).

- `machine.*`: the board.
  - The 6502 (`devices/cpu/m6502`), the VIC (`devices/video/vic6560`), two 6522 VIAs (`devices/io/via6522`);
  - the address decoding: RAM, the expansion port's blocks, the character ROM, the I/O, colour RAM, BASIC, KERNAL;
  - the V-bus (what an empty address reads);
  - the keyboard matrix, the joystick, paddles and light pen;
  - the datasette (the shared deck: VIA2's CA1, VIA1's PA6 and CA2) and loader acceleration;
  - the serial bus and a 1541 (`devices/storage/drives/cbm1541`).

  Each cycle: the serial bus, the VIC's half (a fetch, four pixels, its sound), then the VIAs and the CPU. The
  interrupt lines reach the CPU a cycle late.
- `keyboard.h`: the keys (the C64 core's names) and their matrix positions.
- `cartridge.*`: cartridge files: PRG-style images, raw images, VICE's VIC20 CRT, merged parts.
- `banked.cpp`: the cartridges that aren't plain ROM: Mega-Cart, Behr Bonz, Vic Flash Plugin, UltiMem, Final
  Expansion 3, and the small ROM-and-RAM ones (Rabbit, Super Expander, Mikro Assembler, Write Now). Derived from
  VICE's `src/vic20/cart` (GPL-2.0-or-later).
- `media.*`: program files (PRG, P00, T64), what the tape slot plays, a D64 made of program files.
- `osk.*`: the on-screen keyboard's layout.
- `vic20.*`: the core: settings, the controller, the firmware, the media slots, the picture (clean, or through a TV or
  monitor), the debugger's services.
- `tests/`: boot, typing, memory, determinism and the debugger (`vic20_boot_tests.cpp`); cartridges, program files,
  a tape with and without acceleration, a disk (`vic20_media_tests.cpp`); the banked cartridges
  (`vic20_cart_tests.cpp`); VICE's test programs and tlr's split tests,
  hidden (`vic20_testprogs_tests.cpp`).

Written for Vitrine. The VIC device names its sources (MAME's `mos6560`, VICE) in its README; the board's wiring
follows VICE's and MAME's descriptions of it (no code taken); the cartridge files' rules are VICE's.
