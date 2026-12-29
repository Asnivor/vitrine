<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# CERBERUS firmware

The files the CERBERUS's BIOS (CAT, written again in C++ in `src/cores/cerberus/`) keeps on its SD card, and the
two BASICs that run on its processors. They are data shipped beside the program, never compiled into it.

| File | What | Size | SHA-1 |
|---|---|---|---|
| `chardefs.bin` | the 256 character shapes that CAT loads into character memory at F000 | 2048 | `5e0080b2c721277d654be1028f9f82e7fa10fd1d` |
| `cerbicon.img` | CAT's start-up picture: 40 columns of tokens, read as a file | 874 | `7bcc1457af3fd1aa53cc37d076bf5c1ae8a13c39` |
| `basicz80.bin` | BBC BASIC for the Z80, Dean Belfield's port, which CAT's `basicz80` runs and which runs `.bbc` listings | 16891 | `0e440877b1e87e8b4312ea5e96b0818f1b61a98c` |
| `capitan.fnt` | the character shapes that the 6502 BASIC loads at F000 when it starts | 2048 | `51554f99f8a712b7c17099a1b4074e3d328927c6` |
| `help.txt` | the list of BIOS commands that CAT's `help` prints | 586 | `e01254a26d007dc3f7e571c61a054f4a8f33f774` |

**Where from:**

- `chardefs.bin`, `cerbicon.img`, `basicz80.bin` and `capitan.fnt` are the files of the maker's uSD
  card, from [TheByteAttic/CERBERUS2100](https://github.com/TheByteAttic/CERBERUS2100), commit
  `56328e71c75e352f5b624a84fc5a25493b8cf233`, folder `Cerberus uSD card files/`, unmodified.
- `help.txt` is from [breakintoprogram/cerberus](https://github.com/breakintoprogram/cerberus), commit
  `fe34f7587e43e49838b209596e61c9dc61e3ba0f`, folder `sd/`, unmodified.

**Licences:**

- TheByteAttic/CERBERUS2100 is MIT, Copyright (c) 2023-2024 Bernardo Kastrup: `licenses/CERBERUS2100-MIT.txt`.
- breakintoprogram/cerberus is MIT, Copyright (c) 2023 Dean Belfield: `licenses/cerberus-MIT.txt`.
- `basicz80.bin` is BBC BASIC (Z80), Copyright (c) 1984-2000 R.T. Russell, under the zlib licence as its source's
  `COPYING` says, in Dean Belfield's version for the CERBERUS: `licenses/cerberus-bbc-basic-zlib.txt`.
- `capitan.fnt` comes from Alexander Sharikhin's 6502 BASIC (BSD-2-Clause), and is on the maker's MIT-licensed card.

The 2080's older BIOS used another banner, `icon2080.img`, which is in breakintoprogram's `sd/` folder and is not
shipped: the core takes whichever of `cerbicon.img` and `icon2080.img` the card has (docs/cerberus.md).

**Not here:** `basic65.bin`, the 6502 BASIC. Alexander Sharikhin's part of it is BSD-2-Clause, but it is made from Microsoft's BASIC 2, whose
licence is not settled. It is on the maker's card, or goes into `userdata/firmware`.
