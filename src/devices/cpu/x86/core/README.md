<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# X86Core

One CPU template, `X86Core<Link, X86Model>`, for the 80186, 80188, 80286, 80386SX, 80386DX and 80486. The folders
`i80186/`, `i80286/` and `i80386/` name its instances and hold their tests. Unlike the 8086 and the V30, which are modelled
by the clock, it works an instruction at a time.

| File | What |
|---|---|
| `x86_core.h` | The class, and what the machine's `Link` gives it |
| `x86_core_execute.inl` | `step()`, prefixes, and the instructions |
| `x86_core_alu.inl` | Arithmetic with its flags, the undefined ones included |
| `x86_core_memory.inl` | Segments, paging and its TLB, the bus, the instruction stream, the stack |
| `x86_core_system.inl` | Reset, faults, interrupts, descriptors, gates, tasks, control and debug registers, LOADALL, savestates |
| `x86_core_timing.inl` | Clocks |

## How it works

- **Faults.** `raise()` notes the first fault of an instruction; every later access of that instruction does nothing.
  `deliver_fault()` then puts the registers back and enters the handler, so any instruction can be restarted. There are no
  exceptions.
- **Memory.** `Link::page()` can hand out host pointers to pages of ordinary memory; the TLB keeps them. Everything else goes
  through `read8` and so on. Call `refresh_pages()` when the memory map
  changes, and `flush_pages()` for the A20 gate. Don't flush after loading a state: the TLB is part of it.
- **Repeated string instructions** make one turn a `step()`, and as many as fit before `until` in `run()`.
- **Clocks** are Intel's published ones, plus bus cycles for unaligned or wide operands, wait states, and waiting for the
  prefetch queue. The 80386 has its prefetcher and decoder modelled beside the execution unit. docs/x86.md has the rules
  and how near they come to a real 80286 and 80386EX.

## Limits

- The 80486's cache isn't modelled: it always hits.
- The 80386's undefined flags after products, quotients and BSF/BSR aren't its own.
- The 80286's exception 9, for a coprocessor operand that runs over its segment's end, is the ordinary #GP or #SS.
- An 80486 with CR0.NE clear doesn't stop at the next x87 instruction until the machine's interrupt comes.

Written for Vitrine from Intel's manuals and the SingleStepTests recordings. The signed division follows the suite's own
reference (MIT, see `x86_core_alu.inl` and THIRD-PARTY-NOTICES.md).
