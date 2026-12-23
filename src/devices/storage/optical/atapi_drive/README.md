<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# ATAPI CD-ROM drive

`AtapiDrive`: a CD-ROM drive on an IDE cable, as in PCs from 1994 on, alone on its cable as the master.

- The packet interface of SFF-8020i by programmed transfers of 16 bits: the signature by which a system tells it from a disk,
  IDENTIFY PACKET DEVICE, PACKET with the byte count limit, the interrupt reasons, sense data and unit attention after a
  change of disc.
- Packets: TEST UNIT READY, REQUEST SENSE, INQUIRY, START STOP, PREVENT REMOVAL, READ CAPACITY, READ (10) and (12), READ CD and
  its MSF form, SEEK, READ SUB-CHANNEL, READ TOC, READ HEADER, PLAY AUDIO (10), (12) and MSF, PAUSE, STOP, MODE SENSE and SELECT,
  SET SPEED, MECHANISM STATUS.
- The disc is a `CdImage` (`../cd_image`). Audio comes out a 1/75 s at a time, for the machine to put into its mix.

Times are in microseconds: data at four times an audio disc's speed, a seek of 60 to 280 ms by distance. Those are a
drive's of the middle nineties, not one drive's measured.

Not there: DMA, a second device on the cable, the tray (the user's to open), several sessions.

Vitrine's own, written from SFF-8020i revision 2.6 and the MMC standard (X3.304).
