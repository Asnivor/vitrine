<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# PowerPC 603

Motorola's and IBM's PowerPC 603 of 1994, the processor of the Bandai Pippin. Our own code, written from the architecture
as published (*PowerPC Microprocessor Family: The Programming Environments* and the 603's user's manual).

| File | What it holds |
|---|---|
| `ppc603.h`, `ppc603.inl` | the processor, a template on the machine it is in |
| `ppc603_recompiler.h`, `.inl` | the same as code made at run time (`cpu/recompiler`), with the same results, clocks included |
| `ppc_decode.{h,cpp}` | which instruction a word is, and its extra clocks |
| `ppc_disassembler.{h,cpp}` | an instruction as text, for the debugger |
| `ppc_float.{h,cpp}` | singles, classes of result and rounding on the host's floating point |

**What is there:** every instruction, in big-endian order; the four pairs of block registers for code and for data; the two
translation tables of 64 entries, which a program of the machine fills after the 603's three "miss" exceptions, with the
second set of r0 to r3; protection and the changed bit; all exceptions but the machine check; the time base, the
decrementer, and the three ways to sleep.

**Floating point** is the host's: its doubles, and `std::fma` for the instructions that multiply and add. What x86 and
ARM do differently, which NaN comes out, is worked out here, so results are the same everywhere.

**Clocks** are an estimate: one for each instruction, more for multiplications, divisions and the like, and the caches'
misses (8K for code and 8K for data, two ways), whose tags are kept for that. The real chip often does two at once, and
waits for results. Data in the caches is never different from memory's, so a program that forgets to flush them works
here and might not there.

**Left out:** little-endian mode, the address breakpoint, the machine check, `fres` and `frsqrte` with the chip's own
errors (theirs are more exact here), and the FPSCR's FR bit. FI and the underflow bit are only set along with the
inexact bit's first time.

**Tests:** `tests/ppc603_tests.cpp`; `tests/ppc603_recompiler_tests.cpp` has the recompiler and the interpreter do 400
made-up programs and compares everything after each stretch.
