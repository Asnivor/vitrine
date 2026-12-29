<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
## Which model to choose

- **Super-80 V1.2** and **V2.2** are the kit as Dick Smith sold it, with 32 columns. Most programs are for these.
- **Super-80M** adds the colour board.
- **Super-80R** and **Super-80V** have a later video board with 80 columns, and floppy disks. Vitrine picks the V when you open a disk.

## Programs

Open a `.ql` file and it starts after three seconds. For a tape, type `L` at the monitor's `>` prompt: the monitor only puts the
program into memory, so you also need to know the address it starts at.

## Disks

The Super-80's ROM has no command for disks. When you open a disk image, Vitrine presses **Start Disk** for you, a button of its own that
loads the disk's system. To do it by hand, put the disk in drive 1 and press Start Disk (in the Core menu, or on a key of your choice under Controls).

- A disk with **CP/M 2.2** ends at `A>`. `DIR` lists its files.
- A disk with the **Super-80 DOS** ends at `A**>`. `DIR` lists what is on each track, and any key shows the next page.

What you save to a disk goes into Vitrine's own copy. Save the disk from the Media screen to keep it as a file.
