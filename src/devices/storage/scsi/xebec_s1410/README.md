<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Xebec S1410

A disk controller board between a SASI bus and ST-506 drives, used by the Iskra Delta Partner and the LSI Octopus.

## Where it comes from

Our own, written from Xebec's *S1410 5.25 Inch Winchester Disk Controller Owner's Manual* (104524C, August 1983).

## The model

- **One drive** on the board, with 32 sectors of 256 bytes on a track or, by the board's jumper, 17 of 512. Its image is a plain one or a
  CHD, whose 512-byte sectors each hold two of the small ones.
- **The bus** is the computer's side: a request for each byte, answered by an acknowledgement. The machine's own card connects it.
- **Commands:** test, recalibrate, sense, format the drive or a track, verify, read, write, seek, set the drive's shape, and
  the sector buffer's and the board's own tests.
- **Time:** the heads' steps, half a turn of the disk and the sectors of a track. The board's own work is estimated.

## Not done

A second drive and the correction of errors: an image has none.
