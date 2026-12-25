<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MC6844

Motorola's four-channel DMA controller (Hitachi's HD6844). The Fujitsu FM-11 moves its disks' bytes with one.

- Origin: Vitrine's own, from Motorola's data sheet.
- The machine moves the bytes: a channel says whether it takes its device's request, where the byte goes and which way.
- Not modelled: the three transfer modes' effect on the processor (the bits are kept), rotating priority and data
  chaining, which no program seen so far uses.
- Tests: `tests/mc6844_tests.cpp` (`[mc6844]`).
