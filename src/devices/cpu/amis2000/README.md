<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# AMI S2000 family

American Microsystems' 4-bit microcontrollers of 1977: `AmiS2152<Link>`, on which Parker Brothers' Wildfire runs.

## Origin

Ported from MAME's `src/devices/cpu/amis2000/` (BSD-3-Clause, hap; `licenses/MAME-handhelds-BSD-3-Clause.txt`).

- `amis2000.h`: the CPU, header-only over the machine's wiring (no virtual calls). `step()` runs one instruction and
  returns its cycles, of four clocks each.
- The figures that the decoder in front of D shows can be given; the S2152 of Wildfire has some of its own.
- `amis2000_disassembler.h`: the mnemonics.

Not here: the S2000 and S2150, which have inputs K where this one has a register for the pitch of its output F, and the
timer that SOS asks. The pitch of F is MAME's guess: a half period is 64 cycles for each step below 16. OUT does nothing.

## Tests

`tests/amis2000_tests.cpp`: arithmetic and skips, the memory's pointer, pages and calls, the outputs with the decoder, the inputs
and the pitch.
