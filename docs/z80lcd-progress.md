# Z80 portables with an LCD: progress

The worker's log (branch `cl/z80lcd`), for whoever goes on with it. Brief: Amstrad NC100 and NC200, Epson PX-8 and PX-4, Canon X-07.

| Machine | State |
|---|---|
| NC100, NC150, NC200 | Written whole, with document, cards, bezels, test ROM and tests. Not built. To check: keys that start a card and a disk, sound, the lids' drawing, the digests of `tests/roms/nc100` |
| PX-8 | Not started |
| PX-4 | Not started |
| X-07 | Not started |

Shared: `cores/shared/disk_station` can have one drive (`DiskMechanism::drives`).
