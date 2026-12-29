<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
## Which model

Most Nascom software is on cassette, for the Nascom 2 with Nas-Sys 3. For disks, choose "Nascom 2 with NAS-DOS" or "Nascom 2 with CP/M". Vitrine picks between those two by itself when you open a disk from the game shelf.

## NAS-DOS disks

Vitrine starts NAS-DOS and then the disk, if the disk has something that starts by itself. Otherwise it lists the files. To do it by hand, type `ED000` and press Enter, then:

- `]D` lists the disk
- `]E:NAME` runs a file
- `]U` starts the disk

Each side of a disk is separate and has its own list of files.

## CP/M disks

A system disk starts by itself and stops at the `A>` prompt. `DIR` lists the files, and a program starts by its name without `.COM`. A disk of games usually has no system on it. Start from a system disk in the first drive, put the games in the second, and type `B:`.

## The Advanced Video Card

The card is a setting of the Nascom 2, and adds colour graphics on a screen of its own. CP/M uses it for 80 columns: *Ladder* and *CatChum* need that, so run `AVCTXT` from the system disk first.
