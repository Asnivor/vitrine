<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# COP400 (COP410, COP420, COP421, COP444)

National Semiconductor's four-bit microcontrollers, `Cop420<Link>`: the Apple Lisa's keyboard, mouse and clock
controller is a COP421 running its own ROM, and the games of `src/cores/cop400` have one of the family each.

## Origin

Ported from MAME's `src/devices/cpu/cop400/cop400.cpp` and `cop400op.hxx` (BSD-3-Clause, Curt Coder;
`licenses/MAME-lisa-BSD-3-Clause.txt`), without the CMOS parts. Checked against National's *COP420/COP421
Single-Chip N-Channel Microcontrollers* data sheet.

- `cop400.h`: the CPU, header-only over the machine's wiring (no virtual calls). `step()` runs one instruction cycle,
  which is sixteen clocks in the Lisa's part.
- `Cop400Model` tells the family apart: the COP410 (and COP411) with 512 bytes and 32 nibbles, whose digits 0 to 7
  answer at 8 to 15 as well, and two levels of stack; the COP420 (COP421); and the COP444 (COP404L, whose ROM is
  outside) with 2 KB and 128 nibbles. What the COP410 lacks, such as the timer, isn't taken away: no program uses it.
- A machine can have the CKO pin as an input, which INIL reads, and a call before each instruction for the debugger.
- The timer sets its carry every 1,024 instruction cycles, which SKT tests and clears.
- SIO shifts, or counts falling edges on SI, by EN0. As a shift clock SK's pulse is shorter than a cycle: `sk()` gives
  the level after it.
- Of several LBIs in a row only the first counts.

Different from MAME: an interrupt comes back to the instruction it came before. MAME goes on with the one after it,
so that one is lost.

Not modelled: the MICROBUS option (`cop420.h` has it), the CMOS members and their HALT.

## Tests

`tests/cop400_tests.cpp`: arithmetic and skips, the exchanges, runs of LBI, subroutines, JID and LQID, the timer, the
serial register both ways, and the interrupt. The Lisa's tests (`cores/lisa/tests`) run its real ROM.
# COP400

National Semiconductor's COP400 family of 4-bit controllers; so far the COP420, for the NewBrain (`src/cores/newbrain`),
where it runs the keyboard, the display and the cassettes.

## Where it comes from

Written for Vitrine from National Semiconductor's COP420 data sheet and COPS family user's guide, and from facts in
MAME's COP400 (`src/devices/cpu/cop400/`, BSD-3-Clause, Curt Coder), against which its odd cases were settled.

## What it does

- `cop420.h`: the processor, one instruction cycle at a time. It is a template on the machine it is wired to.
- A skipped instruction takes the time it would have run. Of several `LBI`s in a row only the first counts.
- `SIO` as a shift register, with a pulse on SK for each cycle, or as a counter of SI's falling edges.
- The interrupt on IN1, the latches behind `INIL`, and the MICROBUS: the host reads and writes `Q`, and its write clears
  G0.
- `cop400_disassembler.h`: National's mnemonics.

## Not modelled

- The CKO pin (`INIL` gives 0 for it), the L pins' output levels, and HALT and the timer instructions of the later CMOS
  parts.
- Within a cycle, everything happens at once.
