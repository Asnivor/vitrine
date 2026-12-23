<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Tapes of the CUTS interface

The files SOLOS and CUTER write on a Sol-20's tapes, and SVT, the text form of such a tape that J. Battle's Solace emulator
introduced and archives of Sol software use.

A file on the tape is fifty zeros and a 1, a header of sixteen bytes (a name of five characters, a zero, the type, the size,
the load address, the start address and three spare bytes) with its check, then the data in blocks of 256 bytes, each with its
check. The Exidy Sorcerer's monitor writes the same blocks (`formats/sorcerer_tape`), with a second leader after the header.

An SVT image is lines of text: `SVT` and a version, then `L` a label, `B` the speed in bauds, `C` tone and `S` silence in
tenths of a second, `H` a header (name, type, size, address, start) and `D` bytes in hexadecimal, the blocks' checks included.
Lines that start with a longer word are remarks.

`read_svt()` makes the signal, `svt_files()` lists the files. Written for Vitrine from SOLOS's own code and eight SVT images;
nothing is ported.

Tests: `tests/cuts_tape_tests.cpp` (`[cuts]`).
