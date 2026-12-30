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

# ARM 32-bit processors (architecture 3)

`Arm32<Link>` in arm32.h is the ARM610, the ARM710 and the ARM7500's processor, for the Risc PC and the A7000, and the ARM60
(the same core without coprocessor 15, so without cache or memory management): big-endian for the 3DO, little-endian for
Seta's ST018 in a Super Nintendo cartridge. Written
from the ARM610 data sheet (ARM DDI 0004), the ARM7500FE data sheet (ARM DDI 0077B, chapters 4 to 7) and ARM's
Architecture Reference Manual for the 26-bit modes' vector exceptions.

It has the six 32-bit modes and the four 26-bit ones, CPSR and SPSRs, MRS and MSR, and coprocessor 15 with the memory
management: sections, large and small pages with their quarters, domains, the look-aside buffer (32 or 64 entries,
replaced in turn) and the fault registers. A write to the vectors from a 26-bit mode aborts.

`run(until)` runs whole instructions until its clock passes `until`; `stop_at()` ends it sooner. The Link supplies:

* memory(physical) for a 4 KB page returns {bytes, writable, first, next}: its memory (null for a device) and what an
  access costs outside the processor, in the machine's units, for the first word and for each that follows it.
* read_device(physical, byte) and write_device(physical, value, byte). A byte is on every lane of a write, and is taken
  from its own lane of a read.

Words in memory are little-endian for every model. A big-endian processor finds its bytes in the other order in them, so
byte 0 of a word is its top one. refuse_access(), called while a device is read or written, makes that access a data abort.

Timing is by the data sheet's table 5-7: a fetch, a read or a write each take a cycle of the core's clock when the
cache or the write buffer has them, and a memory access when not; a line of the cache is four words read together. The
cache keeps only which lines are in it. The write buffer holds eight words in up to four runs. Not done: the clocks'
synchronisation, instructions that carry on during a line fill, and data that goes stale in the cache when a program
changes its page tables without a flush. There is no floating-point unit, so those instructions trap, as they do on
every model but the ARM7500FE.

# Thumb and architecture 4T

`thumb.h` lists instructions of the ARM7TDMI for a debugger: `arm7tdmi_disassemble` in ARM state, `thumb_disassemble` in Thumb state.

`Arm7tdmi<Link>` (`arm7tdmi.h`, `.inl`) is Vitrine's own processor for the PocketStation, from ARM's data sheet: both sets of instructions, the seven
modes, the two interrupt lines, aborts, and each instruction's fetches, internal cycles and transfers in their order, which `Link` counts. `[arm7tdmi]` tests
it. It has no coprocessors: their instructions are undefined, as without any on the bus. The Game Boy Advance has NanoBoyAdvance's processor
(`src/cores/gba/nanoboyadvance`), which is bound to its memory.
