<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Reality Signal Processor

The interpreter follows N64brew's Reality Signal Processor CPU Core and
Interface pages. The scalar unit uses separate 4 KiB instruction and data
memories. The two program counters keep a pending branch across a run limit,
single step or state restore. Every change of IMEM invalidates the corresponding
decoded instruction. Loading a state invalidates the entire decode cache.

The board provides `rsp_read`, `rsp_write` and `rsp_break` and owns DMA,
SP status and interrupt lines. The caller supplies an issue budget in RCP
clocks. The decoder caches register masks alongside each instruction.
An independent scalar and vector instruction can issue together. A branch
delay slot issues alone. Three cycles of register and load history survive
run boundaries and state restores. A stalled single step waits for issue.
The vector unit uses eight 16-bit lanes and signed 48-bit accumulators.
The scalar C++ vector arithmetic, division tables and transfers follow
the ares interpreter under the ISC licence, as do the pipeline rules.

| File | What it is |
|---|---|
| `rsp.h` | the state, the interpreter's loop and the decode cache |
| `pipeline.h` | which registers an instruction takes and gives, what pairs, what waits |
| `scalar.inl`, `vector.inl`, `transfers.inl` | the instructions |
| `rsp_recompiler.h`, `rsp_recompiler.inl` | the recompiler |

The recompiler makes blocks for an address and a state of the pipeline
together, because which instructions pair and how long each waits follows from
those two. The code itself only counts cycles, once for each stretch. Scalar
instructions become the host's own; vector ones call the interpreter's
functions. Blocks are kept with the words they were made from, so a program
that comes back into IMEM finds its old ones. Where the budget ends inside a
stretch the interpreter does the rest. The `[rsp][recompiler]` test runs
made-up programs on both, with budgets of any length and changes of IMEM, and
compares everything after every run.

The local systemtest base checks pass in both VR4300 modes. Its timing
tests are disabled. Hardware timing validation and SIMD remain open.
