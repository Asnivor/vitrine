<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Atari 8-bit disk images

`DiskImage` holds an Atari 8-bit's disk as its drive sees it: numbered sectors, and for a protected disk's ATX where each sits on
its track and what the drive's controller says reading it. It loads ATR, XFD, DCM and ATX, and writes ATR (ATX for an ATX).
`disk_report()` tells the disk panel its tracks, sectors and files.

The DCM decoder and the ATX layout are derived from Altirra (GPL-2.0-or-later, Avery Lee); the rest is Vitrine's own. The Atari
800 core uses it, and so does the media tool to look inside DCM and ATX. Its format tests are
`src/devices/storage/floppy/formats/atari8/tests/disk_image_tests.cpp`; the core tests are tagged `[atari800]`.
