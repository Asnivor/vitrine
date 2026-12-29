<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Suwa Seikosha SMC1102 and SMC1112

A CMOS processor with a controller for a liquid crystal display, made by what is now Seiko Epson: 2K of ROM, 128 nibbles of RAM.
It is a relation of Texas Instruments' TMS1100 ([`../tms1000`](../tms1000/README.md)): the same arithmetic, the same instructions
and the same order within a page. The SMC1112 is the one that takes less current. Tiger's K-2-8 has it beside a TMS1400.

`smc1102.h` is a template over the machine's link, and runs whole instructions of four clocks. What differs from a TMS1100:

- Calls are four deep, in a ring of return addresses. A return leaves the chapter's buffer alone.
- An interrupt comes from a line or from the timer, as SELIN chooses. It calls page 14, and puts X, Y, the status and the
  buffers aside, which INTRTN brings back. One more instruction runs after INTEN.
- The timer counts down every 8192 clocks, or 512, and starts again from what TMSET gave it.
- TASR shifts the accumulator into 32 bits, and TSG puts these on one of the display's four commons. There are no outputs O.
- SETR and RSTR work whatever X is.

HALT does nothing here, as in MAME: no program that is known has it.

## Where it comes from

What the chip adds, and the instructions by its table of micro-instructions, are from MAME's
`src/devices/cpu/tms1000/smc1102.cpp` (BSD-3-Clause, hap). The licence is in `licenses/MAME-handhelds-BSD-3-Clause.txt`. Tests:
`tests/smc1102_tests.cpp`.
