<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# COP400 (COP420, COP421)

National Semiconductor's four-bit microcontrollers, `Cop420<Link>`: the Apple Lisa's keyboard, mouse and clock
controller is a COP421 running its own ROM.

## Origin

Ported from MAME's `src/devices/cpu/cop400/cop400.cpp` and `cop400op.hxx` (BSD-3-Clause, Curt Coder;
`licenses/MAME-lisa-BSD-3-Clause.txt`), with only the COP420 and COP421 kept. Checked against National's *COP420/COP421
Single-Chip N-Channel Microcontrollers* data sheet.

- `cop400.h`: the CPU, header-only over the machine's wiring (no virtual calls). `step()` runs one instruction cycle,
  which is sixteen clocks in the Lisa's part.
- The timer sets its carry every 1,024 instruction cycles, which SKT tests and clears.
- SIO shifts, or counts falling edges on SI, by EN0. As a shift clock SK's pulse is shorter than a cycle: `sk()` gives
  the level after it.
- Of several LBIs in a row only the first counts.

Different from MAME: an interrupt comes back to the instruction it came before. MAME goes on with the one after it,
so that one is lost.

Not modelled: the MICROBUS option, the other members of the family.

## Tests

`tests/cop400_tests.cpp`: arithmetic and skips, the exchanges, runs of LBI, subroutines, JID and LQID, the timer, the
serial register both ways, and the interrupt. The Lisa's tests (`cores/lisa/tests`) run its real ROM.
