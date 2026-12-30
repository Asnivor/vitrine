<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# SCSI CD-ROM drive

`ScsiCdrom`: a double-speed SCSI-2 CD-ROM drive as a bus target, with `ScsiDisk`'s interface.

- **Written for Vitrine** from ANSI X3.131-1994 (SCSI-2), chapters 8 and 14. The commands and the sound are
  `ide/atapi_cd.h`'s, whose packets are SCSI-2's; READ, SEEK, MODE SENSE and MODE SELECT of six bytes are added here.
- **Time:** 150 sectors a second, reading on after the last one asked for; 200 ms for a seek to any other.
- **Not modelled:** disconnection, 512-byte sectors, PLAY AUDIO TRACK/INDEX, more than one session.
- **Tests:** `../controllers/wd33c93/tests/wd33c93_tests.cpp` drives it through the WD33C93.

Direct tests: `tests/scsi_cdrom_tests.cpp`, tag `[cdrom]`.
