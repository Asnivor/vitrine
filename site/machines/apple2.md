<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
## Which model to use

The Enhanced IIe runs most software. If something from before about 1983 doesn't work on it, try the II+. For 3.5-inch disks, use the IIc Plus or the separate Apple IIGS.

## Loading by hand

| To do this | Type this |
|---|---|
| Start the disk in drive 1 | `PR#6`, or switch the machine off and on |
| List a disk | `CATALOG` |
| Run a BASIC program | `RUN NAME` |
| Run a machine code program | `BRUN NAME` |

Type in capitals on the early models, as they have no lower case.

## Disk images

The `.dsk`, `.do` and `.po` formats only store the data on a disk, so copy-protected software won't run from them. Look for a `.woz` image of it.

## Sound card

The Apple II to the IIe have a Mockingboard in slot 4. Games that support it, such as *Skyfox*, play their music on it in stereo. To take it out, turn off **Mockingboard** in the machine's settings.

## Hard disks

The Apple II to the IIe take hard disk images of up to 32 MB (`.hdv`, `.2mg` or `.po`) in **Hard disk 1** and **Hard disk 2**. Put one in and reset the machine, and it starts from there. Collections such as *Total Replay* come this way. The disk must be ProDOS, since DOS 3.3 can't use a hard disk.

## CP/M

The Apple II to the IIe have Microsoft's SoftCard, a Z80 processor, in slot 2. Put a CP/M disk for the SoftCard in drive 1 and it starts by itself. It uses 80 columns, which programs such as WordStar expect.

The II and II+ have an 80-column card in slot 3, the Videx Videoterm. In BASIC, type `PR#3` to switch to it, and press Reset to go back to 40 columns. It needs its own two ROMs; without them the machine has 40 columns.

There is a clock in slot 5, so ProDOS dates files without asking. You can set its date under Machine settings. ProDOS works the year out from the weekday, so it may show a different year from yours.

## Printing

The Apple II to the IIe have Apple's parallel printer card in slot 1. Type `PR#1` to print what follows and `PR#0` to go back to the screen. In a program that asks for the interface card, choose the Apple parallel card in slot 1. The pages go to a file in the `printer` folder, beside your saved states.

## Mouse

The IIc and the Laser 128 have a mouse as standard. For the Apple II to the IIe, turn on **Mouse card** in the machine's settings. It goes in slot 4, or in slot 5 if the Mockingboard is fitted.
