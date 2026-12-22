# CP/M volume

A disk read and written as the CP/M 2.2 filing system on it, in the layouts AMSDOS and ParaDOS use: the
format from the first sector ID on track 0 (&C1 AMSDOS data, &41 AMSDOS system, &01 IBM, &91 ParaDOS
80), files from the directory, sectors by track and ID. Reads and writes go through the FluxDisk, so a
write is the disk's like any drive's. It is in `cpm_volume.{h,cpp}`.

## Where it comes from

Ported from the CpmVolume class in CPCHawk's `M4Board.cs`, the author's own work, so it carries
Vitrine's plain GPL header. Used by the CPC's M4 Board (its SD card); tested through
`cpc_peripheral_tests.cpp`. Its in-memory unit tests are in `tests/cpm_volume_tests.cpp`.
