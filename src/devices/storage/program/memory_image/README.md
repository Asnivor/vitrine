<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Programs as text

The three ways a program for a single-board computer is written down: Intel HEX, MOS Technology's paper tape format (the
KIM-1's, SYM-1's and AIM-65's monitors punch it) and a plain dump, an address and bytes to a line. `read_memory_image()`
tells them apart and gives the bytes with their addresses; it checks the checksums the first two have.

Vitrine's own, from Intel's *Hexadecimal Object File Format Specification* and the KIM-1 *User Manual*, appendix F.

Tests: `tests/memory_image_tests.cpp` (`[memory_image]`).
