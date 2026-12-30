<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# Western Digital WD1793 floppy controller

An MFM floppy-disc controller implementing WD1793 positioning, read, write and track-format
commands, with separate track, sector and data registers and host-polled DRQ/IRQ signalling.
It shares the MFM track, drive and CRC machinery in
`src/devices/storage/floppy`.

Used by the Sharp X1, Hector, TVC, Sanyo MBC-55x, DEC Rainbow, Poisk, FM Towns and other cores; the older ones have moved to
`../wd1772/` (as a WD1793), which works at the disk's own speed in both densities. It has no third-party origin in
this folder; Vitrine writes it against the Western Digital controller behaviour.

`ready_tied` (off by default) is for machines whose drives' READY line is tied true, as the Sharp X1's is: a fitted
drive then reports ready with no disc in it, and a command runs and finds only the empty track (Record Not Found)
instead of failing at once with Not Ready.

`paced_reads` (off by default; the X1 turns it on) makes Read Sector work as the disc turns: the first byte comes
when the sector reaches the head (from the drive's rotation, past its ID field), then each byte when its 16 cells
have passed, at the track's own timing when a flux image recorded one (`MfmTrack::timing`), else 32 us a byte in
double density. A byte the host hasn't read when the next arrives sets Lost Data, and the command ends two byte times
after the last, once the CRC has passed. Without it, bytes move as fast as the host reads them, which the other
cores' timing was written against; each can turn it on once its tests pass with it. Read Track gives the track's own
bytes, gaps and CRCs too, from the index pulse; paced, it ends at the next one even if nobody read them. MichTron's games
for the Sanyo MBC-550 look for the CRCs of their odd track 1 that way.

`set_rates` is for machines that change the chip's clock (1 or 2 MHz) and the data rate for high-density disks, as the FM
Towns does, and `unreadable` for a disk that was recorded at another density than the machine has set: the drive is ready,
but no sector is found.

`paced_writes` (off by default; the Sanyo MBC-550 has it) does the same for Write Sector: the first request comes as the
sector does, a byte that is late is written as zero with Lost Data, and one that never comes ends the command.

`head_time_ms` (0 by default; the Sanyo MBC-550 has 1680) gives the chip its HLD and HLT lines: a command that reads or
writes waits that long after the heads were let go, and `head_loaded()` says when they are down, which a machine whose
motors HLD runs passes on to its drives. They stay down for 15 turns after the last command.

`unread_address_ends` (off by default; the Korvet turns it on) ends a Read Address command with Lost Data within a
revolution when the host leaves its bytes unread, as the chip does. The Korvet's CP/M tries the densities in turn and
takes the one at which the command ends.

A Force Interrupt with bit 2 set (`&D4`) interrupts at every index pulse until the next command. The Zenith Z-100's CP/M
finds out with it whether a disk is turning.

`exact_steps` (off by default; the DEC Rainbow turns it on) ends a seek when the time of its last step is up, as the
datasheet has it. Without it a seek takes one step's time more, which the other cores were tried with. The Rainbow's
self-test times it.

`read_signal` hands a read a recording that comes from elsewhere than a drive: the Rainbow's self-test sends the
controller a track from its printer port.
