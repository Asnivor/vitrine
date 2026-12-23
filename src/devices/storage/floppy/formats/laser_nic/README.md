<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# VTech Laser 350/500/700 disks (`.nic`)

`NibbleDisk`: a disk of the Laser 500 family as the bit cells under the head, read from a `.nic` image and written back.
Vitrine's own; the layout was read off the images and checked with the machine's ROM, VT-DOS and CP/M.

**The image.** 8192 bytes a track, the bytes as the controller reads them, every one with its highest bit set (Apple's
group code and its marks). 40 tracks or a few more; an image of 80 or more has the second side after the first. The
drive turns past fewer bytes than that, so an image is padded: with zeros at the end of a track, which are no bytes at
all, or with &FF between the sectors.

**The cells.** A track is 50000 cells of 4 us, one turn at 300 RPM. The &FF before a mark are written with two more zero
cells, which is how a reader finds where a byte starts; and only so has the ROM the time to look at each byte of a gap.
Reading an image, the longest gaps lose bytes until the track fits.

**A sector.** &D5 &AA &96, volume, track, sector and their exclusive-or in two bytes each, &DE &AA; then &D5 &AA &AD,
342 bytes and a check byte, &DE &AA. 16 sectors of 256 bytes. The volume number is 170 on VT-DOS's disks and 205 on
CP/M's.

`tests/`: a synthetic image to cells and back, two sides, other files refused.
