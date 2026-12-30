<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# R3000

Vitrine's interpreter and recompiler for the PlayStation's LSI processor. Written from the
CPU Specifications, Memory Map and Memory Control sections of psx-spx.

Call step with a concrete bus and geometry unit. The bus receives virtual
addresses, a burst continuation flag for instruction reads, byte lengths for
data reads and aligned data with a bit mask for writes. It adds wait states to
the clock passed by reference. The geometry unit numbers control registers
32 to 63 and returns the command latency in CPU clocks.

`r3000_recompiler.h` makes the host's instructions from the lines of the
emulated code cache (`docs/recompiler.md`). It needs a few more functions of
the bus, listed at its class. Unaligned loads and stores, exceptions,
coprocessor 0 and running without the cache are left to the interpreter.
`r3000_recompiler_tests.cpp` runs 300 made-up programs on both and compares
the whole state after every stretch.

The tests use independent instruction and data ports. The PlayStation board
provides fetch errors, scratchpad and store queue. Its local tests compare
coprocessor exceptions and execution from I/O against console logs. CPU
state participates in board replay. Trace mode, cache diagnostics and precise
coprocessor hazards need more tests. The disassembler prints geometry
commands numerically.
