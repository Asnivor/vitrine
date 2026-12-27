<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Tapes, disks and other media

A drive or deck takes a queue of files, a zip archive, or whatever you drop on the window.

## Putting media in

Each machine has its own sockets: a deck, one to four drives, a cartridge slot, a hard disk, a card. Open **Media** to see them. A socket takes several files at once, for games on two tapes or four disks, and the machine's menu moves to the next one.

The machine's page here lists the kinds of file each socket takes. [Formats](../formats.html) has all of them.

## Starting by itself

When you use **Run**, drop a file on the start screen or start a game from the shelf, Vitrine does what the machine's owner would have done. It types the command, presses Play and waits. Press any key of the machine to stop it and carry on yourself. To turn it off, use **Start a shelf game by itself** under **Settings > Vitrine**.

## Tapes

A tape plays through the machine's own loader, so turbo loaders and loading screens work. The deck in the side panel shows the programs and blocks on the tape: click one to wind there. **Tape loading** is set to **Fast**: while the tape plays, the machine runs as fast as your computer can take it. Set it to **Normal speed** to wait as long as people did. A few machines, the Spectrum among them, have quicker ways of their own in their menus.

**Record** writes what the machine saves to a blank tape, on the machines that have it so far.

## Disks

Disks work at the level of the drive's controller, so protected disks run from images that kept their protection: IPF, SCP, HFE, KryoFlux and each system's own kind. What a program writes to a disk stays in the machine's memory and in your saved states. To write it back to the file, turn on **Write changed disks back to their files** under **Settings > Vitrine**, or save the disk with a new name.

## Cards and hard disks

A few machines can't do much without a card or hard disk of system files, the Spectrum Next for one. Vitrine says so when you start one without it.
