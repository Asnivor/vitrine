<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Intel HEX

Programs for the Altair 8800 and the IMSAI 8080 as the hexadecimal text their assemblers punched. `read_intel_hex()` gives the
parts of memory a file fills and the start address in its last line.

The Microtan 65's `.hex` files, which mix this with another emulator's notation, are read by
`src/devices/storage/snapshot/microtan`.

Written for Vitrine from the format's description. Tests: `tests/intel_hex_tests.cpp` (`[intel_hex]`).
