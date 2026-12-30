<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Mitsubishi MELPS 4 family

The four-bit one-chip processor M58846: Coleco's and Gakken's Frogger and Gakken's Jungler. `Melps4<Link>` is a class template over the
chip's pins, an instruction at a time, with its two timers and its interrupt input.

- `melps4.h`: the processor, derived from MAME's `src/devices/cpu/melps4/` (BSD-3-Clause, hap; see `THIRD-PARTY-NOTICES.md`).
- `melps4_disassembler.*`: Mitsubishi's mnemonics. Vitrine's own.

Not known, as in MAME: whether the second timer can interrupt (here it only sets its flag), and what some bits of the timers'
control do. The output array and the instructions that go through it aren't here.

Tests: `tests/melps4_tests.cpp` (`[melps4]`). The games of `src/cores/vfdgames` run it too.
