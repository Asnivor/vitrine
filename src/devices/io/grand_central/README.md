<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Grand Central's interrupts

Grand Central is the input and output chip of the first PCI Power Macintoshes and the Pippin. This is its interrupt
controller: 32 lines, a mask, and an event latched for each line that rises. In the mode that Apple's 68K emulator uses, the
end of a request is an event as well. The chip's other parts have folders of their own: `io/dbdma`, `io/z8530`,
`sound/awacs`, `storage/scsi/controllers/mesh` and `ncr53c96`. The machine puts them together.

**Ported from** MAME's `src/mame/apple/heathrow.cpp` (BSD-3-Clause, R. Belmont).

**Tests:** `tests/grand_central_tests.cpp`.
