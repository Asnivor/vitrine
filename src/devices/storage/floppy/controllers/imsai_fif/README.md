# IMSAI FIF

The IMSAI 8080's floppy disk interface: two boards with an 8080 of their own, which take orders at port &FD and move whole
sectors to and from the computer's memory by themselves. Four 8-inch drives of 77 tracks of 26 sectors.

- The board's own program isn't run (no dump is known); `ImsaiFif` does what it did: orders to carry out a descriptor, to
  set a descriptor's address, to restore drives and to protect them.
- A descriptor has the command and drive, the result, the track, the sector and the address of the data. Read, write,
  format a track and verify are there; verify always succeeds.
- An order takes as long as the head's way and the disk's turn to the sector; the bytes all move at its end.
- Results other than "done" and "drive not ready" are told apart by their upper half only in the software seen; the exact
  codes here are guesses.

Written for Vitrine from what the software does: IMSAI's monitor ROM, IMDOS' and two CP/Ms' boot sectors, disassembled.

Tests: `tests/imsai_fif_tests.cpp`, tag `[imsai_fif]`.
