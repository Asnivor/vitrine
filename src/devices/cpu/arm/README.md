<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# ARM 26-bit processors

Vitrine's implementation from chapter 2 of VLSI's 1990 Acorn RISC Machine Family Data Manual.
Arm<Link> runs one instruction at a time. Reset and jump refill the two prefetched words.
The Link owns time and supplies these calls.

* read(cycle, address, byte, user, fetch) returns ArmRead with an aligned word or addressed byte and an abort flag.
* write(cycle, address, value, byte, user) returns true for a data abort.
* idle(cycle) records internal I and coprocessor C cycles.
* Optional coprocessor(instruction, value) returns the busy cycle count or a negative number to decline.
  For MCR it receives the value, for MRC it supplies it. coprocessor_word(value) exchanges one LDC/STC
  word and returns true to request another.

Memory transfers are N or S. After a store the next instruction prefetch is N. The memory
controller can merge an internal cycle and following fetch as described in tables 7 and 9.
Use arm_disassemble for a single instruction at a byte address.

ARM3 and ARM250 enable SWP. ARM3 also implements CP15 and a 4 KB unified virtual cache
(chapter 3, pp. 3-44 to 3-47). An optional fast() callback prices cache hits and internal
cycles at FCLK. Without it the Link sees an I cycle. A miss fetches four aligned words
as N S S S. Replacement is deterministic. Overlap during line fills, clock synchronisation
delays and external bus locking during SWP are outstanding.
Unspecified multiply flags preserve C. No FPA is included.
