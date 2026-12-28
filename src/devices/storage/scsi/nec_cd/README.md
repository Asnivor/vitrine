<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# NEC CD-ROM² drive

NecCd attaches at ID zero on ScsiBusTarget. The host presents selection and ACK edges with step()
and clocks sample() at 44,100 Hz. Mount a CdImage that outlives the drive, or nullptr for an empty tray.

READ(6) supplies 2048-byte data blocks at single speed. D8 and D9 select the start and end by LBA,
BCD MSF or BCD track. DA pauses, DD returns position Q and DE reports the directory.
The bus, the current audio sector and the next block deadline are state. Seek time is approximated
by one sector for data and immediate positioning for audio.

References are the Hu7 CD BIOS manual and the command descriptions in ares pce/pcd/scsi.cpp.
The synthetic mixed-mode and ISO tests run under [neccd].
