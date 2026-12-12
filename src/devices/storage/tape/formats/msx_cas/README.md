<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MSX CAS

The MSX's tape image: the bytes the BIOS writes to tape (TAPOUT), with no timing. An 8-byte marker
(&1F &A6 &DE &BA &CC &13 &7D &74) stands where each header (the 2400 Hz tone before a block) was. Each marker sits on
an 8-byte boundary, with padding before it.

**Vitrine's own code.** The signal is made as the BIOS makes it (the MSX Technical Data Book's cassette interface,
and the BIOS's TAPOON and TAPOUT):
- FSK at 1200 baud: a 0 is one cycle of 1200 Hz, a 1 two cycles of 2400 Hz;
- each byte is a start bit (0), its eight bits least significant first, and two stop bits (1);
- each block comes after a pause and a header of 2400 Hz:
  - a long header (16000 cycles, about 6.7 seconds) and a 2-second pause before a file's first block;
  - a short one (4000 cycles) and a 1-second pause before the others.

A file's first block is the one whose data starts with ten bytes of &D0 (BLOAD), &D3 (CLOAD) or &EA (an ASCII
file), then its six-character name. Each block is named on the tape panel from it.

One block per marker. Each block keeps its bytes in `TapeBlock::data`, from which the MSX core's flash loading
answers the BIOS's TAPION and TAPIN.

The TSX format, used for MSX tapes in the TZX family, needs no reader of its own: it is a TZX whose data is in block
&4B (Kansas City Standard). `formats/tzx` reads that block.
