<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Satellaview memory pack

The 8M pack that goes into the Satellaview's base cartridge and into a few others: a flash memory of Sharp's, the LH28F800SU. Packs of
16 and 32 megabits, which were never sold, work the same way.

## Where it comes from

ares' `ares/sfc/slot/bsmemory` (ISC), commit 620acad1fa. Rewritten.

## The model

- The commands to write a byte, a word or a page, to erase one block or all, to lock a block, to read the status, the maker's code, the page, the pack's
  signature and how often each block was erased.
- Erasing a block takes 0.3 seconds, one block after the other. Everything else is done at once.
- Not there: pausing, the ready line, waking from sleep. The packs with a ROM instead of a flash memory are taken for flash.

Tests: `[bs_memory]`.
