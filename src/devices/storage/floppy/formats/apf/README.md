<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# APF Imagination Machine disks

`flux_from_apf_disk()` turns an image into flux and `apf_disk_from_flux()` back. A disk has 34 tracks on one side, in
single density (FM), each of eight 256-byte sectors numbered 1 to 8: 69,632 bytes. The layout is what the BASIC
cartridge's `INIT` writes (its routine at 68BEh, read for this) and its test program's "TRACK (0 TO 33)".

An image is the sectors in order, as the disk holds them. The machine's data bus reaches the FD1771 inverted, so the
bytes in a file are the complement of those the CPU sees. No disk of this machine is known to have survived as an
image, so this order is Vitrine's own, and that of MAME's old driver (40 tracks, 8 sectors, first ID 1).

`tests/apf_disk_tests.cpp`: an image there and back, the sectors' IDs, and other sizes refused.
