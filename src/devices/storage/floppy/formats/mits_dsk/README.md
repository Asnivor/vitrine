# DSK (MITS)

The disks of the Altair 8800's 88-DCDD: 77 tracks of 32 hard sectors of 137 bytes, 337,568 bytes in all, as every Altair
emulator keeps them. A few have 96 bytes more, which are left out when one is written back. `is_mits_disk()` looks for the
bit each sector's data begins with and the track's number.

Written for Vitrine from the images in circulation. Format tests are in `tests/mits_dsk_tests.cpp`;
controller tests are `../../controllers/mits_dcdd/tests`, tag `[mits_dsk]`.
