# Z80 portables with an LCD: progress

The worker's log (branch `cl/z80lcd`), for whoever goes on with it. Brief: Amstrad NC100 and NC200, Epson PX-8 and PX-4, Canon X-07.

| Machine | State |
|---|---|
| NC100, NC150, NC200 | Written whole, with document, cards, bezels, test ROM and tests. Not built. To check: keys that start a card and a disk, sound, the lids' drawing, the digests of `tests/roms/nc100` |
| PX-8 | Written whole, with document, card, bezel, test ROM and tests. Not built. To check: the tone's pitch (BASIC's `SOUND`), the first start's questions, loading from capsules and disks, the switch, digests of `tests/roms/px8` |
| PX-4, PX-4+ | Written whole, as the PX-8. Not built. To check: the same, and disks through the byte-level protocol |
| X-07 | Written whole, with document, card, bezel, test ROM and tests. Not built. To check: BASIC's start (6748 bytes free with 8K, as on a photograph), tapes, `BEEP`'s pitch, Off and On, the XP-140 card, digests of `tests/roms/x07` |

Shared: `cores/shared/disk_station` can have one drive (`DiskMechanism::drives`). `cores/shared/epson_drives` answers the messages for a TF-20,
`epson_drive_line` has the protocol's bytes round them for the PX-4; `epson_sub_cpu` and `epson_keyboard` are both Epsons'.
