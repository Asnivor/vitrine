<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# Western Digital WD1793 floppy controller

An MFM floppy-disc controller implementing WD1793 positioning, read, write and track-format
commands, with separate track, sector and data registers and host-polled DRQ/IRQ signalling.
It is used for the Beta Disk interface and shares the MFM track, drive and CRC machinery in
`src/devices/storage/floppy`.

Used by the MSX, Microbee, Sharp X1 and ZX Spectrum cores, and also wired into the
Colour Genie, Lynx, MTX and Spectravideo disk hardware. It has no third-party origin in
this folder; Vitrine writes it against the Western Digital controller behaviour.

`ready_tied` (off by default) is for machines whose drives' READY line is tied true, as the Sharp X1's is: a fitted
drive then reports ready with no disc in it, and a command runs and finds only the empty track (Record Not Found)
instead of failing at once with Not Ready.

`paced_reads` (off by default; the X1 turns it on) makes Read Sector work as the disc turns: the first byte comes
when the sector reaches the head (from the drive's rotation, past its ID field), then each byte when its 16 cells
have passed, at the track's own timing when a flux image recorded one (`MfmTrack::timing`), else 32 us a byte in
double density. A byte the host hasn't read when the next arrives sets Lost Data, and the command ends two byte times
after the last, once the CRC has passed. Without it, bytes move as fast as the host reads them, which the other
cores' timing was written against; each can turn it on once its tests pass with it.
