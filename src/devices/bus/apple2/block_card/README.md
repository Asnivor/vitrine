<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Hard disk card

Two hard disks for the Apple II to the IIe, in slot 7. It isn't a copy of a real card. It has the least that ProDOS asks of
one, with firmware of our own, so that hard disk images work without anybody's ROM. Up to 32 MB each, ProDOS's limit.

## How it works

`firmware.asm` is the 256 bytes that the machine sees at $C700. The ROM finds the card before the Disk II in slot 6 and starts
block 0 of the first disk; if there is no program in it, the search goes on. ProDOS calls the driver, whose place is in the
last byte, with its request at $42 to $47 (*ProDOS 8 Technical Reference Manual*, 6.3). The driver works these ports:

| Port | |
|---|---|
| $C0F0 | write: do command 0 to 3 (status, read, write, format); read: 0, or ProDOS's error |
| $C0F2 | bit 7: the disk |
| $C0F3, $C0F4 | the block |
| $C0F5 | the block's bytes, one after the other |
| $C0F6, $C0F7 | the disk's size in blocks |

A block takes the processor about 8 ms, as it did with the first hard disk cards; the disk itself takes no time.

With no disk in either drive the card can't be seen, so the machine starts from its floppy as always. Once a disk has been
put in, the card stays until the machine is reset without one: a system started from it still needs the driver.

DOS 3.3 has no driver for it. SmartPort calls, which only later cards had, aren't answered.

## Tests

`tests/block_card_tests.cpp` runs the firmware on a 6502. The Apple II's tests start a disk.
