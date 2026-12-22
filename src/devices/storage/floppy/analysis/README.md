# Floppy analysis

## Holds

- `disk_info.h`, `disk_info.cpp`: disk and track reports, sector and catalogue data, and `emu::DiskInfo` conversion.
- `disk_protection.h`, `disk_protection.cpp`: recognised +3/CPC disk protections and special formats.
- `gcr_disk_info.h`, `gcr_disk_info.cpp`: CBM DOS catalogue and protection reporting for Commodore GCR disks.

## Used by

The analysis code is used by amstradcpc, atom, bbcmicro, c16, c64, cgenie, dragon, einstein, enterprise, electron,
lynx, msx, mtx, mz, oric, pcw, samcoupe, sorcerer, svi, trs80, vic20, x68000, zxspectrum and their disk-information tools/tests.

## Where it comes from

`disk_info.h` and `disk_info.cpp` are Vitrine-owned; `disk_info.cpp` derives its MZ filesystem readers from michalhucik's
mzdisk `src/libs/mzdsk_ipldisk/*`, `src/libs/mzdsk_cpm/*`, and `src/libs/mzdsk_mrs/*` under GPL-3.0.
`disk_protection.h` is Vitrine-owned and documents signatures taken from SAMdisk, CPCWiki and the original ZXHawk
detection. `gcr_disk_info.h` is Vitrine-owned.

## Tests

The analysis is exercised in `src/devices/storage/floppy/tests/disk_protection_tests.cpp` (`[floppy][diskinfo]` and
`[floppy][protection]`), `floppy_tests.cpp` (`[floppy]`), `sam_format_tests.cpp` (`[floppy][sam][diskinfo]`),
and `src/cores/c64/tests/c64_disk_tests.cpp` (`[c64][disk]`).
Direct general and GCR report tests live in `src/devices/storage/floppy/tests/disk_info_tests.cpp` (`[diskinfo]`).
