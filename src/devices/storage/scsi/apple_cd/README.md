<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple's CD-ROM drive

The drive of the AppleCD SC and the AppleCD 150: a Sony CDU-8002 at single speed, whose program knows Apple's own
commands beside the usual ones. Apple's CD-ROM software for the Macintosh and the Apple II looks for that name and
sends those commands, so an ordinary SCSI-2 drive (`../cdrom`) won't do.

It is a target on the bus's lines (`../bus_target`), over a disc image (`../../optical/cd_image`).

| Command | What |
|---|---|
| 08, 28 | Read blocks, of 2048 bytes or of 512 as MODE SELECT sets |
| C0, 1B | Eject, unless 1E has locked the disc in |
| C1 | The table of contents: the first and last track, the lead-out, or the tracks from one on |
| C2, C3 | Where the head is (the Q channel), and a sector's address |
| C8, C9 | Find a place, and play from it or to it: a block, a time or a track |
| CA, CB | Pause, and where to stop |
| CC, CE | What the sound is doing, and the volume of each side |

Times are the disc's own, in BCD, from two seconds before the first track.

**Speed:** as a `Speed` says: how many times 75 sectors a second, how long the head takes to the next track and across
the disc (between them by the root of the distance), and the buffer. The usual one is the AppleCD SC's: single speed, three
tenths of a second for any distance, 32 sectors. `kQuadruple` is a drive of 1996, such as the Pippin's. The drive reads on
into its buffer, so reads in order wait only for what is not there yet.

## Origin

The commands and what they answer are ported from MAME's `src/devices/bus/nscsi/cd.cpp` (BSD-3-Clause, Olivier
Galibert). The speed, the buffer and the playing are ours. MAME counts times from the first track; here they are the
disc's.

## Not modelled

- CD scan (CD) plays from the place given at the normal speed.
- The front panel's volume wheel, headphones and eject button.
- The AppleCD 300's SCSI-2 audio commands.

## Tests

`tests/apple_cd_tests.cpp`, tag `[applecd]`.
