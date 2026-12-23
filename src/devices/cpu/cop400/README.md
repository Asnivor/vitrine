<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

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
