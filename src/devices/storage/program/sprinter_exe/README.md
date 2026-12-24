# Sprinter programs (EXE)

A program for Estex DSS, the Peters Plus Sprinter's operating system. Not a PC's EXE: it starts with the letters `EXE`.

| Offset | What |
|---|---|
| 0 | `EXE` and a version |
| 4 | four bytes: where the code starts in the file |
| &10, &12, &14 | where it goes in memory, where it starts, and its stack |

Written from the headers of programs (Cross Chase, those on the DSS 1.60 disk). `disk_with_sprinter_exe()` puts one on an empty 720K
disk with DOS's FAT12, so that a program that comes by itself can go into a drive. Tests: `tests/sprinter_exe_tests.cpp`.
