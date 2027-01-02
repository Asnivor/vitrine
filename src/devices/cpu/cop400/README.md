<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# COP400 (COP410, COP420, COP421, COP444)

National Semiconductor's four-bit microcontrollers, `Cop420<Link>`: the Apple Lisa's keyboard, mouse and clock
controller is a COP421 running its own ROM, the Grundy NewBrain's COP420 runs its keyboard, display and cassettes, and the games of `src/cores/cop400` have one of the family each.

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
- The MICROBUS option: a host reads and writes Q, and its write clears G0.
- `cop400_disassembler.h`: National's mnemonics.
- SIO shifts, or counts falling edges on SI, by EN0. As a shift clock SK's pulse is shorter than a cycle: `sk()` gives
  the level after it.
- Of several LBIs in a row only the first counts.

Different from MAME: an interrupt comes back to the instruction it came before. MAME goes on with the one after it,
so that one is lost.

Not modelled: the L pins' output levels, the CMOS members and their HALT. Within a cycle, everything happens at once.

## Tests

`tests/cop400_tests.cpp`: arithmetic and skips, the exchanges, runs of LBI, subroutines, JID and LQID, the timer, the
serial register both ways, and the interrupt. The tests of the Lisa
and the NewBrain run their real ROMs.
