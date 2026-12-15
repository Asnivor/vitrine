# Japanese 2D and D88 floppies

Sharp 2D holds cylinders in order, side zero first, 16 sectors of 256 bytes per face.
D88 preserves MFM sector order, IDs, deleted marks and common CRC errors. Based on
MAME 2d_dsk.cpp and d88_dsk.cpp. Single 2D and 2DD images only. FM, HD, concatenated
volumes and label preservation are outstanding. Raw 2D needs explicit selection because
other machines use the same byte count.
