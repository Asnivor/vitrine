<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# VR4300

NEC's VR4300 of 1995, the 64-bit MIPS processor of the Nintendo 64, at 93.75 MHz. Derived from ares' (ISC), commit
e4500a5579214f1236e09016e2267b181cdbb859, `ares/n64/cpu`, and put into Vitrine's own form.

| File | What it holds |
|---|---|
| `vr4300.h`, `vr4300.inl` | the processor, a template on the machine it is in |
| `vr4300_float.{h,cpp}` | its floating point on the host's, with the same results on every host |

**What is there:** every instruction, with 64-bit and 32-bit addressing in the three modes; the translation table of 32 pairs
of pages; both caches with their contents (16K of code, 8K of data), so that a program that forgets to write them back goes
wrong as it does on the real one; the cache instruction; all exceptions that a program can bring about; the timer; both byte
orders; the bits that coprocessor 0 keeps and those it doesn't; coprocessor 2, which isn't there but has a latch.

**Floating point:** MIPS' NaNs, the results that are left to software ("unimplemented operation") and the flush to zero are
worked out here. So is the underflow, since x86 and ARM decide it before and after rounding.

**Clocks:** one for each instruction, more for multiplications, divisions and floating point, and the caches' lines. What an
access past the caches costs is the machine's to say.

**Different from ares:** the register "random" follows the clock, so that a movie plays back; the first segment can be set not
to be cached; the exact address, not its word's, is noted when a part of a word can't be reached.

**Left out:** the watch exception, and the waits between an instruction and the one that needs its result.

**Tests:** `tests/vr4300_tests.cpp`. All the processor's tests of n64-systemtest 2.0.2 pass (30 December 2026, on a board of
memory only); those that fail there are of the console's other chips.
