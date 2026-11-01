<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# ATA

An ATA (IDE) hard disk or CompactFlash card on an 8-bit host interface, and its image. The SAM Coupé's Atom Lite
interface uses it (8-bit transfers), and its original Atom (16-bit, the host's two latches splitting each word).

**Written from:** the ATA/ATAPI-4 and CompactFlash specifications (the registers, the commands, the IDENTIFY DEVICE
words, CFA's 8-bit transfer feature) and the RS-IDE HDF format's description (the header: signature, version, flags,
data offset, IDENTIFY data). SimCoupe's `Base/ATA.cpp` and `Base/HardDisk.cpp` (GPL-2.0-or-later, Simon Owen) were read
for what a SAM's DOS asks of the drive. Vitrine's own code.

## The image (`AtaImage`)

- **HDF** (RS-IDE 1.0 or 1.1): a header (`RS-IDE`, &1A, the version, flags, the sectors' offset), the drive's
  IDENTIFY data (106 bytes in 1.0, 512 in 1.1), then the sectors. The geometry comes from IDENTIFY words 1, 3 and 6.
  Images with halved sectors (flag bit 0: only each word's low byte stored) are refused.
- **Raw**: a whole number of 512-byte sectors. A geometry is made up (2 to 16 heads, 32 or 63 sectors a track,
  within 1023 cylinders where it can be), with IDENTIFY data for a CompactFlash card that does LBA and 8-bit
  transfers.
- **Writes** never change the image given. They go to an overlay of up to 16,384 sectors (8 MB), allocated when the
  image is opened, so no write in a frame allocates. A write past that fails as a bad sector would. States carry the
  overlay (its LBAs and data), not the disk; `contents()` gives the image with the writes, to save it back.

## The device (`AtaDevice`)

- **The registers:** the command block (CS0: data, error/features, sector count, sector, cylinder low and high,
  device/head, status/command) and the control block (CS1: alternate status, device control with SRST).
- **Transfers:** the data register moves two bytes a time, or one once SET FEATURES &01 has turned 8-bit transfers on
  (&81 off; &66 keeps the setting over a soft reset, &CC drops that).
- **Commands:** READ SECTOR(S) (&20/&21), READ MULTIPLE (&C4), READ VERIFY (&40/&41), WRITE SECTOR(S) (&30/&31), WRITE
  MULTIPLE (&C5), IDENTIFY DEVICE (&EC), SET FEATURES (&EF), EXECUTE DEVICE DIAGNOSTIC (&90), CHECK POWER MODE (&E5),
  and standby, idle and sleep (&E0-&E3, &E6), accepted and ignored. Others abort (ERR, ABRT).
- **Addressing:** LBA (28-bit) or CHS, counting on through the registers for a multi-sector transfer.
- **Timing:** none. The drive is never busy; DRQ shows while the buffer has data to give or room to take.
- **Device 1** is never present: its registers read 0, as the empty bus does in SimCoupe.

## Tests

`tests/ata_tests.cpp`: HDF and raw images, IDENTIFY, LBA and CHS reads and writes in both transfer modes, multi-sector
transfers, the overlay (and the image left unchanged), and the state round trip.
