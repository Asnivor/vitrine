<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sharp SM8500 (SM85CPU)

`Sm8500<Machine>` in sm8500.h is the processor of Sharp's SM8500 series and of the SM8521 in the Game.com. The Machine
has the memory and the registers of the chip around it; the comment above the class lists its functions. Interrupts,
their masks' levels and the clock belong to that chip (`devices/soc/sm8521`), which calls `interrupt()` between
instructions.

| File | What is in it |
|---|---|
| `sm8500.h` | the registers, the instructions, their cycles |
| `sm8500_disassembler.h`, `.cpp` | the listing, in the words of `tools/testrom/cpu_sm8500.py` |

It is a rewrite of MAME @ db241df3f0 `src/devices/cpu/sm8500` (BSD-3-Clause, Wilbert Pol), checked against the
instruction tables of Sharp's data sheet of the SM8521.

Where it differs from MAME:

- The overflow flag of `ADDW`, `ADC` and `ADCW`, and of `INC`, is that of the sum.
- `-(r)` uses the register after it has gone down.
- An address made from a byte and an offset stays in the first 256 bytes.
- MAME's cycles for memory by a word disagree with each other: a byte takes 11 with an offset and 15 without a register,
  a word 18 and 14. We give the bytes the words' order. Nobody has measured it, as far as we know.

## Open

- The instructions that Sharp's table leaves empty go through the vector at 101Eh. How long that takes is a guess.
