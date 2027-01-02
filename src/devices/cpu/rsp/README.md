<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Reality Signal Processor

The interpreter follows N64brew's Reality Signal Processor CPU Core and
Interface pages. The scalar unit uses separate 4 KiB instruction and data
memories. The two program counters keep a pending branch across a run limit,
single step or state restore. Every IMEM write invalidates the corresponding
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
The local systemtest base checks pass in both VR4300 modes. Its timing
tests are disabled. Hardware timing validation and SIMD remain open.
