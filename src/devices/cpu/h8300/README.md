<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Hitachi H8/300

`H8300<Machine>` in h8300.h is the processor of Hitachi's H8/300 series: eight registers of sixteen bits, 64K, and
instructions of two or four bytes. The Machine has the memory and says how long each access takes; the comment above the
class lists its functions. The chip around it decides which interrupt comes next and calls `interrupt()` between
instructions (`devices/soc/h8_328`).

| File | What is in it |
|---|---|
| `h8300.h` | the registers, the instructions, their states |
| `h8300_disassembler.h`, `.cpp` | the listing, in the words of `tools/testrom/cpu_h8300.py` |

It is Vitrine's own, written from the H8/300L programming manual (the instructions, and table 2-4 with the cycles of
each) and the hardware manual of the H8/330 (interrupts, and `EEPMOV`'s time). Flags and the decimal corrections were
compared with MAME @ db241df3f0 `src/devices/cpu/h8/h8.lst`.

## Not known

- What an instruction does that the manual leaves empty. Ours do nothing and take one word.
- What a division by nought, or with a quotient of more than eight bits, leaves. Ours leaves the register alone, or
  keeps the low eight bits.

## Open

- `MOVFPE` and `MOVTPE`, which wait for a slower clock, do nothing.
- Fetches are not ahead of their time: a program that overwrites the very next instruction sees the new one.
