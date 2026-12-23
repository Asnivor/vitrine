<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# IDE drives

`IdeChannel` is an IDE cable with two drives on it, each a hard disk or an ATAPI CD-ROM drive, for machines that read
the registers a word at a time and wait for the drives' interrupt. `AtapiCd` is the CD drive's commands.

- **Hard disks**: read, write and verify sectors by cylinder, head and sector or by block, one or several (READ and
  WRITE MULTIPLE) to an interrupt; IDENTIFY; INITIALIZE DEVICE PARAMETERS; the power commands. The owner keeps the
  sectors (`IdeDisk`).
- **Resets**: a software reset leaves the disks' shape and block size alone unless SET FEATURES CC asked otherwise; a
  hardware reset restores them.
- **CD-ROM**: data in 2,048 or 2,352-byte sectors, the contents table, the position, audio tracks (`next_sample()` gives
  them at 44,100 Hz), volumes, and the sense data.
- **Time**: every command keeps the drive busy for about what a drive of 1993 took (12 ms for a seek; a double-speed CD, which passes a few sectors or takes
  60 to 300 ms by the distance).

Written from the ATA (X3.221-1994) and ATAPI (SFF-8020i) documents; no code was ported. The CD's mode page 0F, which
NEC's MS-DOS driver needs, and what it does to times are known from Neko Project II's `cbus/atapicmd.c`.

**Not there:** DMA, disks beyond 128 GB, writing to CDs, several sessions, CD subchannels other than the position.

`devices/storage/ata/` is another ATA device, for 8-bit machines with CompactFlash cards: it answers at once, and has no
interrupt.

Used by `cores/pc98`. Tests: `tests/ide_channel_tests.cpp`.
