<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Funtech Super A'Can

Core `supracan`, in `src/cores/supracan/`: the console that Funtech sold in Taiwan from October 1995, with chips made by UMC. One model, twelve cartridges.

## The machine

| Part | Where |
|---|---|
| 68000 at 10.74 MHz (the oscillator's 53.693175 MHz divided by five) with 64K | Moira, `supracan.cpp` |
| UM6618: the picture, with 128K | `devices/video/um6618` |
| UM6619: a 65C02 at 3.58 MHz with 64K, the messages between the processors, a timer, two transfers | `supracan.cpp` |
| the UM6619's sampler of sixteen voices | `devices/sound/um6619` |
| the cartridges' UM6650, which the console's ROM asks for sixteen bytes | `lockout.h` |
| cartridges of one or two chips with 32K of battery RAM | `devices/storage/cartridge/super_acan` |

A line is 684 of the 68000's clocks, a frame 262 lines: 59.9 in a second. A frame of the core ends as the picture's 240 lines do. The
68000's map is at the head of `supracan.cpp`, the picture's registers at that of `um6618.cpp`, the sampler's at that of `um6619_sampler.cpp`.

**Origin.** The map, the clocks, the picture and the sound are ported from Funacan @ 7517ca0727 (GPL-3.0-or-later), whose authors compared it with recordings
of consoles. Its `docs/licensing.md` says that it took behaviour, and no code, from a core for MiSTer that is GPL-2.0-only. We haven't read that core.
MAME's driver @ db241df3f0 (BSD-3-Clause) was read beside it.

**ROMs.** Three, all needed: `docs/firmware.md`. The 68000's tries the cartridge and goes away for good; the two others are what the sound processor's memory
begins with. The files have the bytes of each word changed over, but for the first 4K of the first sound ROM.

**The UM6650.** Its ROM of sixteen bytes has been dumped (`umc6650.bin`) but isn't in the common set. Without it the core makes up a key: "UM", six noughts,
" (C)" and the four sums that the console's ROM works out. That ROM compares nothing else. In the dumped key the six say "C 1994", and its sums are what
the core's arithmetic gives for its text. No game is known to look at the six.

**Transfers.** Both kinds hold the 68000 from the end of the instruction that starts them; the beam, the timer and the sound go on meanwhile. On the
console they take the bus after the present bus cycle.

**Cartridges** are taken in either order of their bytes. A set of two chips (Slight Saga) is joined with the program first.

## Checked

- `tests/roms/supracan`: our own three ROMs and a cartridge of 64K: memories, transfers, interrupts, sound, both controllers, all layers, in 320 and 256 dots.
- `[supracan]` starts the eleven cartridges that are at hand. Rebel is missing.

## Open

- When in a line the picture's registers and memory are read; here a line is drawn when it begins.
- How long the timer's steps are in the modes A201h and A20Fh, and the waits of the sound's memory: Funacan's values, not measured.
- A limit on the sprites in a line, and interlace, which Boom Zoo may ask for.
