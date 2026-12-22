# Commodore 1571

The double-sided 5.25-inch drive, emulated as the computer it is (`cbm1571.{h,cpp}`). It is a 1541 with more
added:
- a second head;
- a 2 MHz mode;
- a 6526 CIA for the C128's fast serial bus;
- a WD1770 for MFM disks;
- a 32K DOS.

On a C64 it starts in 1541 mode: one side, at 1 MHz. The DOS command `U0>M1` switches it to its own mode, which
reads both sides of a D71 at 2 MHz. It runs on a 2 MHz clock in lockstep with the machine; at 1 MHz, the
processor and its chips take every other tick.

- **Memory:**
  - RAM at $0000-$07FF;
  - VIA1 at $1800 and VIA2 at $1C00;
  - the WD1770 at $2000;
  - the CIA at $4000;
  - the DOS at $8000-$FFFF.
- **VIA1:**
  - **Port B and CA1** carry the serial bus, as on the 1541, including the hardware ATN acknowledge.
  - **Port A** carries:
    - PA0, the track 1 sensor;
    - PA1, the fast serial direction;
    - PA2, the side;
    - PA5, the 2 MHz switch;
    - PA7, BYTE READY.
  - At 2 MHz the DOS polls PA7 in a loop longer than the head's pulse. So PA7 latches as a byte completes and
    clears when the DOS reads it (VIA1's port A) or reads the byte (VIA2's port A).
- **VIA2 and the read/write electronics** are the 1541's: `cbm1541/gcr_head.*` (`CbmGcrHead`) is shared by
  both drives, and adds the second side. The electronics run from the 16 MHz clock at either processor speed.
- **The disk:** `floppy/media/gcr_disk.*`. A double-sided disk has a second set of 84 half-tracks.
  - A **D71** holds 1366 sectors: side 1 is laid out as a D64; side 2 has tracks 36-70, whose headers carry
    those numbers and which use the speed zones of tracks 1-35.
  - A **G71** ("GCR-1571") is a G64 with both sides' half-tracks.

## Where it comes from

This is Vitrine's own code. The sources are:
- the 1571's documented wiring (Commodore's service material and schematic);
- the DOS's use of VIA1's port A, as its disassembly shows;
- the 1541's model (see `cbm1541/README.md`).

No emulator's code is used. The ROM (310654-05, `c64.1571`) is Commodore's and stays local
(`tests/data/local/firmware/c64`).

## Tests

`tests/cbm1571_tests.cpp` (`[cbm1571]`), the drive on its own with its DOS (local ROM: they SKIP without it), on a
serial bus driven by hand at the KERNAL's pace (`tests/support/cbm_drive_host.h`):
- it boots in 1541 mode (`73,CBM DOS V3.0 1571`, one side, 1 MHz);
- in 1541 mode a D64 lists and LOADs, and U1 block reads in each zone land on the right half-track;
- VIA1's PA0 (the track 1 sensor, read with M-R) is 0 only at track 1;
- after `U0>M1` it runs at 2 MHz: block reads of a D71's second side select the second head, its files LOAD, and
  `U0>M0` goes back; a SAVE in that mode writes back (`to_d71`);
- write protect (`26, WRITE PROTECT ON`), a second disk with the same ID seen as new, and a state saved mid-LOAD at
  2 MHz carrying on to the same bytes, deterministically.

`src/cores/c64/tests/c64_disk_tests.cpp` (and the C128's):
- a D71 lays out with both sides;
- with the local ROMs, a D64 lists and LOADs in 1541 mode;
- after `U0>M1`, a program on a D71's track 36 (the second side) LOADs and RUNs.

## Faults found by the tests (2026-12-22)

- **Nothing could be written in the 1571's own mode.** PA7's BYTE READY latch cleared only when VIA2's port A was
  read. The DOS's 2 MHz write loops (`BIT $180F / BMI / STA $1C01`, at $97BC in 310654-05) never read it, so after
  the first byte every poll saw a byte ready and the DOS wrote the whole block at once: `25, WRITE ERROR` on every
  SAVE after `U0>M1`. The poll of PA now takes the latch too.
- **A disk change went unseen** (the write-protect sensor; see `../cbm1541/README.md`). The `Cbm1571` section is
  version 2, with the sensor's time left.

## Not yet

- **Burst (fast serial) transfers.** The CIA's SP is not wired to DATA, nor CNT to SRQ. Only a C128 uses them.
- **MFM disks through the WD1770,** for CP/M and IBM formats. The controller is there, but no disk reaches it.
- **The disk panel** shows the first side only.
