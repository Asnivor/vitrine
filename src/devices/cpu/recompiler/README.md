<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# What the recompilers share

A recompiler turns a machine's program into the host's own instructions and keeps them. This folder knows no processor of
any machine; each one's translation is beside its interpreter (`ppc603/ppc603_recompiler.*`). The design, the rules and how
it is checked are in `docs/recompiler.md`.

| File | What it is |
|---|---|
| `code_memory` | the executable memory: Windows, Linux and macOS each have their own way to write what will be run |
| `emitter` | writes instructions for x86-64 and ARM64 alike, through sljit |
| `code_pages.h` | which code was made from which 4K of memory, and what goes when the memory is written to |
| `register_cache.h` | which of the guest's registers are in the host's at the moment |

## How a translation is made of them

- The state is the interpreter's own object. `saved(0)` holds its address for as long as the code runs.
- Blocks jump to one another through `CodePages`' entries, never straight, so that a block is dropped by one store.
- A block looks at the clock once, at its start, and is entered only if its last instruction still begins before the next
  event. What the caches add isn't known then: after a miss the block asks again.
- Any instruction can be left to the interpreter's function. That is how a translation begins, and rare cases stay so.
- Nothing is allocated after the start: the emitter's memory and the code's are taken once, and all code is dropped when
  they are full.

Without a code generator for the host, or where the system forbids it, `CodeMemory::available()` is false and the
interpreter does everything.

The instructions are written by [sljit](https://github.com/zherczeg/sljit) (Zoltan Herczeg, BSD-2-Clause), in
`external/sljit`. The rest is our own.
