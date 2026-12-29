<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# NEC V810

`V810<Link, kind>` in v810.h is NEC's 32-bit processor of 1992, the uPD70732, as the PC-FX has it, and with
`V810Kind::Nvc` the Virtual Boy's NVC, which adds six instructions and has another number in PIR. The Link has the
memory and says how long the bus takes; the comment above the class lists its functions.

| File | What is in it |
|---|---|
| `v810.h` | the instructions, exceptions, interrupts, the strings of bits, the cache |
| `v810_float.h`, `.cpp` | its floating point, in integers, so that every host gives the same bits |
| `v810_disassembler.h`, `.cpp` | the listing |

What the instructions do is from MAME @ db241df3f0 `src/devices/cpu/v810/v810.cpp` (BSD-3-Clause, Tomasz Slanina,
Angelo Salese), and from the "Virtual Boy: Sacred Tech Scroll" by Guy Perfect (perfectkiosk.net, edition of 21 May
2026), whose author measured them on a Virtual Boy. Where the two differ, the Scroll's word stands: `caxi` takes 26
clocks, `ldsr` and `stsr` 8, `mpyhw` takes 17 bits of its second factor.

## Time

- An instruction in the cache costs what the manual says; one that isn't there costs the reading of its word.
- Without the cache every halfword costs the bus's waits, and the second of an instruction two clocks more.
- Loads that follow each other take a clock less, stores that follow each other a clock more.
- A string of bits goes word by word. An interrupt gets in between two words, and the instruction goes on after it.

## Open

- Nothing overlaps beyond the loads and stores: the chip can go on while a multiplication or a store runs.
- The exact clocks of the strings of bits depend on how both strings lie in their words; we have one number for each kind.
- The state of the cache after a reset is unknown; ours is empty.
- `raise` for a third exception stops the processor until the next reset, as the manual says.
