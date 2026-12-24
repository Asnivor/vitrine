<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# КМД (MY)

The floppy controller of the later DVKs (`src/cores/dvk`), a board on the computer's bus with four drives of 800K: 80
cylinders, two sides, ten sectors of 512 bytes. RT-11 calls its disks MY.

## Where it comes from

Written for Vitrine from:
- the names of the registers' bits in simh-dvk's `pdp11_kmd.c` (Serge Vakulenko, GPL-2.0-or-later);
- the commands, the block of parameters and the errors as dvk-fpga describes them (AGPL-3.0, read for facts, no code);
- what the MC1201.02's ROM (К1801РЕ2-279) and RT-11's MY.SYS do with them.

## How it works

| Register | |
|---|---|
| 172140 | bit 0 go, bits 1 to 4 the command, 5 done, 6 interrupt, 7 data wanted, 8 to 13 high address bits, 14 reset, 15 error |
| 172142 | written while bit 7 is set: the address of four words. Read: the errors, the drive and the side |

The words are the drive, the side (bit 2) and high address bits; the memory address; the sector and, in the high byte, the
cylinder; and the number of words. A transfer goes on over sectors, sides and cylinders until the words are done. Command 17
(octal) loads the disk's first sector to address 0. The interrupt's vector is 170.

The disk turns: each sector takes until its last byte has passed the head, and its words then move at once.

## Not exact

- Reading an ID, setting parameters and seeking end without giving anything back; what the board gives is not known.
- How long the motors go on turning (3 seconds) and the settling time (15 ms) are estimates. Steps take 6 ms.
- A formatted track is filled with zeros.
