<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Super A'Can cartridges

What a file of a Super A'Can cartridge looks like, for the console and for the shelf: whether it is one, and its bytes in
the 68000's order. Vitrine's own; tests in `tests/super_acan_cartridge_tests.cpp`, tag `[supracan]`.

A cartridge has the 68000's vectors at 0 and, at 2000h, the table that the console's own ROM compares before it lets the
program run. Common images have the two bytes of each word changed over.
