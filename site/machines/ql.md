<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
## Starting a program

Press `F1` for a monitor or `F2` for a television. The QL then looks at the Microdrive cartridge in drive 1 and runs the program called `boot` if there is one.

## The CST Thor

The Thor 8 is a QL in a new case, with two floppy drives and a PC's keyboard. It tests its memory for about 25 seconds, then asks
for `F1` or `F2` like a QL. A disk with a program called `boot` starts by itself.

For a hard disk, choose "SCSI hard disk" in the machine's settings and put in a blank image of 21 MB. Prepare it once with
`FORMAT "win1_*name"`. The star is needed.

## Loading by hand

`DIR mdv1_` lists a cartridge, and `LRUN mdv1_name` loads and runs a BASIC program. Floppy disks need a disk interface. With one fitted, the drive is called `flp1_`.
