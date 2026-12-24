<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# FM-11 2HD sector images

The plain sectors of the Fujitsu FM-11's 2HD disks: 77 x 2 x 26 x 256 bytes in MFM, with a first track of 128-byte
sectors in FM.

- Origin: Vitrine's own, from the OS-9 system disk kept at roug.org and what the FM-11's boot ROM reads.
- A disk that was written to is saved as a D88, which holds both densities.
- Tests: `tests/fm11_raw_tests.cpp` (`[fm11raw]`).
