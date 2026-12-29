<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# SA-1

Nintendo's RF5A123, a second 65C816 at 10.74 MHz in some of the Super Nintendo's cartridges, with the parts round it.

## Where it comes from

ares' `ares/sfc/coprocessor/sa1` (ISC), commit 620acad1fa. Rewritten. The processor is `devices/cpu/w65816`.

## The model

- **Time** is in the console's clocks, two for a cycle. The ROM and the chip's own RAM answer in one cycle, the battery's RAM in two. When the console
  is at the same memory the chip waits; the console never does.
- **Jumps** into the ROM cost a cycle more, and so do branches to odd addresses.
- **Vectors** come from registers for both processors.
- **Copies** stop the program. The two that make characters of a bitmap work as the console reads, or for each row that the program writes.
- **Protection** of both RAMs, the four movable blocks of the ROM, the window with a byte for each dot.
- Left out: a Satellaview memory pack in the cartridge.

Tests: `[sa1]`.
