<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# QL microdrive

The Sinclair QL's microdrives and their cartridges: an endless loop of video tape with two tracks, passed at 100,000
bits a second on each, once round in about eight seconds.

- `MicrodriveTape` is the cartridge, held as the pairs of bytes recorded along it and where it is erased. The erased
  stretches are the gaps the ZX8302 interrupts on, and the machine writes, erases and formats the tape anywhere.
- `MicrodriveChain` is the drives: the select bit clocked along them, the motor of the one that holds it, and one bit
  from each track at every tick.

## Images

Read: QLAY `.mdv` (174,930 bytes), MDI (136,170 bytes) and Q-emuLator's Mdump 1 and 2 (`Mdv*Dump`). Mdump and MDI
sectors are given their preambles, and Mdump's their checksums. MDI's rising sector order is turned round, since a tape
is numbered downwards when it is formatted. Tapes are written back as QLAY, found on the tape by their gaps and preambles
as the ROM finds them.

The tape is as long as the sectors in the image; a blank image is the longest, 255 sectors.

Images made or renamed on a PC often carry checksums left from their previous contents. `repair_stale_checksums` puts
right the ones that match those known leftovers, and leaves every other bad checksum as it is.

Mdump 2's list of bad sectors isn't used: those sectors are blank in the image.

## Not modelled

The time the motor takes to reach speed, wow and flutter, and tape wear.

## Origin

Ported from MAME's `imagedev/microdrv.cpp` (BSD-3-Clause, Curt Coder and Sylvain Glaize): the timeline, the gap lengths
(from Minerva's driver) and the way back to an image. MDI and Mdump, states and write protection are Vitrine's, from
*Microdrive image formats* in the QL Homepage collection. The Spectrum's Interface 1 has its own drives in the ZX
Spectrum core: one track, different timing and different images.
