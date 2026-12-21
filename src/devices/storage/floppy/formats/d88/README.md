# Japanese 2D and D88 floppies

Sharp 2D holds cylinders in order, side zero first, 16 sectors of 256 bytes per face.
D88 preserves MFM sector order, IDs, deleted marks and common CRC errors. Based on
MAME 2d_dsk.cpp and d88_dsk.cpp. Single 2D and 2DD images only. FM, HD, concatenated
volumes and label preservation are outstanding. Raw 2D needs explicit selection because
other machines use the same byte count.

The reader follows MAME's tolerance for real-world D88 metadata: 0x1000 is accepted as
the sector count 16 for broken VFMAN converters, zero data-size fields mark
unformatted/no-data sectors, mismatches between the sector `N` code and data-size field
use the actual data-size field, and incomplete track boundaries stop that track cleanly.
