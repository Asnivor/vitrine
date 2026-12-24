<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# TRS-80 Model 100 machine code (`.co`)

The file these machines keep a machine-code program in: its load address, length and start address, then its bytes. It is
turned into the tape CSAVEM would have recorded, a header block and a data block, each with 512 bytes of leader, and is
loaded with CLOADM or `RUNM "CAS:"`.

- `m100_co_format.h/.cpp`: our own, written from the Model 100's ROM.
- Tests: `tests/m100_co_tests.cpp`, tag `[m100_co]`.
