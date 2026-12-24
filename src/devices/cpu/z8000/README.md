<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Z8000

Zilog's Z8001, the 16-bit processor of 1979 with 128 segments of 64K (the Olivetti M20, `src/cores/m20`). `Z8001<Link>`
is a class template over the machine's bus, without virtual calls.

| File | Contents |
|---|---|
| `z8000_registers.*` | The register file (bytes, words, longs and quads over the same 32 bytes), the FCW with its two stack pointers, and the arithmetic with its flags |
| `z8001.h`, `z8001.inl` | The processor: fetching, addressing, instructions, traps and interrupts |
| `z8000_disassembler.*` | One instruction in Zilog's notation, segmented or not |

## Where it comes from

- MAME's `z8000.cpp` and `z8000ops.hxx` (BSD-3-Clause, Juergen Buchmueller and Ernesto Corvi), for the instruction
  set's encodings and the trap mechanism.
- Zilog, *Z8000 CPU Reference Manual* (1982): the clocks of each addressing mode, and the disassembler's notation.
- github.com/tpaxia/z8000_test (MIT): what a real Z8001 did with some two thousand short programs. Flags that the manual
  calls undefined follow these, and so do odd addresses: a word at an odd address or port is the one below it, while an odd
  stack pointer stays odd through PUSH, POP and traps.

## How it is timed

An instruction at a time: its clocks are added before its memory and port accesses. Block instructions run one turn a
step, so that an interrupt can come between turns, as on the chip. The clocks of taking an interrupt (46) and of codes that
mean nothing (10) are estimates.

## Not modelled

- An extended processing unit: its instructions trap, unless the FCW says that there is one, and then do nothing.
- Memory refresh: the counter can be read and written, and doesn't count.
- The Z8002's own status area and stack frames. Non-segmented mode is complete.

## How it is checked

`tests/z8001_capture_tests.cpp` replays 1879 of the real chip's captures from `tests/data/z8000/z8001_captures.txt`; what
a capture leaves unspecified isn't compared. `tests/z8001_tests.cpp` has the traps, interrupts, clocks, state and
disassembler.
