<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Atari ST floppy images

ST holds 512-byte sectors in cylinder, head and sector order. FastCopy DIM adds
a 32-byte header. Magic Shadow Archiver stores each side of a cylinder separately,
either verbatim or with E5 run coding. The writer emits uncompressed MSA tracks.
Only full, ordinary sector images can be written. The read-only STX v3 reader uses the
recorded position of each sector, track lengths, data marks and individual fuzzy bits.
A sector whose heading is part of another's data is laid where that data has it. Its data
mark may be half a cell out of step, as in Turrican, so that each sector's data are the other's
clock cells; both keep their own. `st_program_disc` puts one TOS program in the AUTO folder of a
fresh disc, of 720 KB or, for the TT and the Falcon, 1.44 MB. Per-block speed variations remain open.
