<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# SCSI

| Folder | What |
|---|---|
| `controllers/mb89352/` | Fujitsu MB89352 SCSI protocol controller (the X68000 SUPER and XVI) |
| `controllers/mesh/` | Apple's MESH (the Bandai Pippin) |
| `controllers/ncr53c96/` | NCR 53C96 SCSI controller (the Macintosh Quadra 700) |
| `controllers/wd33c93/` | Western Digital WD33C93A SCSI bus interface controller (the Amiga 3000) |
| `chain/` | Several targets on one bus: hard disks by ID and a CD-ROM drive |
| `cdrom/` | A SCSI-2 CD-ROM drive as a bus target |
| `disk/` | A SCSI hard disk as a bus target |
| `bus_target/` | What a drive that answers on the bus's own lines has in common: the phases and the sense data |
| `apple_cd/` | Apple's CD-ROM drive, at the level of the bus's lines (the Macintosh's) |
| `bus_disk/` | A SCSI-1 hard disk at the level of the bus's lines (the Macintosh's) |
| `ncr5380/` | NCR 5380 controller |
