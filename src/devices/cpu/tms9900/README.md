# TMS9900

Vitrine implementation of the TI-99/4A CPU from the TI TMS9900 Data Manual,
sections 3.5 and 3.6. Call step once per instruction and add READY waits in
the link. The workspace, including saved interrupt contexts, is bus memory.
The CPU samples interrupts between instructions. It does not model individual
clock phases, HOLD or pin waveforms. DIV estimates variable timing from the
quotient. Nested X is bounded to keep recursive guest code from hanging a step.

Run vitrine_tests "[tms9900]" for instruction, status, timing, bus and listing tests.

## TMS9995

`tms9995.h/.cpp` is the TMS9995 of the Tomy Tutor: the same instructions and LST, LWP, MPYS and DIVS, an eight-bit bus,
256 bytes of RAM and a decrementer on the chip, sixteen flags and two interrupt pins. It shares the TMS9900's decoding,
status bits and listings. Each instruction's machine cycles, and how the interrupts are latched, are from MAME's
`tms9995.cpp` (Michael Zapf, BSD-3-Clause, `licenses/MAME-tms9995-BSD-3-Clause.txt`). NMI, HOLD and the
arithmetic overflow interrupt are left out: the machines here don't use them. A machine with wait states calls `stall` from
within the access, as the Myarc Geneve does. `Tms9995<Link, false>` is the MP9537 of the TI-99/8, a TMS9995 without the RAM
and decrementer. How long a division takes is a guess.

Tests: `[tms9995]`.
