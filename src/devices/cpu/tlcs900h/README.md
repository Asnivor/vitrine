<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Toshiba TLCS-900/H

`Tlcs900h<Bus>` in tlcs900h.h is the processor of Toshiba's TMP95C061 and its relatives, among them the chip of the Neo
Geo Pocket. The Bus has the memory, says how wide it is and how long it takes at each address, and lets time go by; the
comment above the class lists its functions. Interrupts and the four channels' vectors belong to the chip around it
(`devices/soc/tmp95c061`): it calls `interrupt()` and `transfer()` between instructions.

| File | What is in it |
|---|---|
| `tlcs900h.h` | the registers, the queue, the instructions |
| `tlcs900h_disassembler.h`, `.cpp` | the listing, in the words of `tools/testrom/cpu_tlcs900.py` |

It is a rewrite of ares @ 620acad1fa `ares/component/processor/tlcs900h` (ISC, Near), with what `DIV` gives when the
result doesn't fit from MAME @ db241df3f0 (BSD-3-Clause, Wilbert Pol).

Where it differs from ares:

- `TSET` puts the bit's opposite into Z, as `BIT` does, and as Toshiba's manual and MAME have it.
- The overflow of `DIV` and `DIVS` is that of the quotient. ares looks at the remainder, which always fits.
- `MDEC1`, `MDEC2` and `MDEC4` go back to the buffer's end from its beginning, as the manual says. ares and MAME do so
  from its end.

## Time

An instruction works for a number of clocks, in which the queue fetches up to four bytes ahead. What the queue has no use
for goes by before the processor's own next access.

## Open

- What the flags are that the manual calls undefined: H of a long sum, P of a long logic instruction, S and V after `BIT`
  and `TSET`. They are 0.
- `LDIR` and `LDDR` read an address twice somewhere on the real chip; by ares' notes the manual isn't clear about where.
  Ours don't.
- The carry instructions with a bit from 8 to 15 of a byte do nothing here.
