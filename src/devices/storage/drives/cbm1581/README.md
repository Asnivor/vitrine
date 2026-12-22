<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Commodore 1581

The 3.5-inch disk drive for the C64 and C128: a 6502 at 2 MHz, 8K of RAM, a 32K DOS (318045-02), an 8520 CIA and a
WD1772 controller, turning an 800K double-sided MFM disk (80 cylinders, two sides of ten 512-byte sectors). It runs
in lockstep with the computer on the serial bus, as the 1541 does (`Cbm1581::tick` at 2 MHz against the machine's
clock).

| Part | Where | Notes |
|---|---|---|
| CPU | `devices/cpu/m6502` | NMOS 6502 |
| CIA | `devices/io/cia6526` | The 8521 model stands in for the 8520 (the DOS doesn't use its binary time of day) |
| Controller | `devices/storage/floppy/controllers/wd1772` | Its INTRQ and DRQ are polled by the DOS |
| Mechanism | `devices/storage/floppy/drives` | `FloppyDriveProfile::kFloppy35`; the motor is the CIA's PA2, not the controller's MO |
| Disk | `devices/storage/floppy/formats/d81` | A D81 as MFM tracks |

**Wiring** (the class comment has the bits): CIA port A carries the side select, /READY, the motor, the device
number's jumpers, the LEDs and /DISK CHANGE; port B the serial bus. ATN going low sets the CIA's FLAG. DATA is pulled
by PB1, or by the ATN acknowledge (PB4) while ATN is asserted: an AND, not the 1541's XOR.

**Sources:** Commodore's 1581 documentation for the memory map and the ports as the DOS uses them, checked against
VICE's 1581 (`drive/iec/cia1581d.c`, `iecbus/iecbus.c`, `drive/iec/fdd.c`) for the side select's sense, ATN on FLAG,
the acknowledge's wiring and the D81's physical layout. No code is taken from VICE.

**Not modelled:** the burst (fast serial) mode, which only a C128 drives.

**Tests:** `tests/cbm1581_tests.cpp` (`[cbm1581]`), the drive on its own with its DOS (local ROM: they SKIP without
it), on a serial bus driven by hand at the KERNAL's pace (`tests/support/cbm_drive_host.h`): it boots
(`73,COPYRIGHT CBM DOS V10 1581`) with a D81 already in; the directory lists (`3159 BLOCKS FREE.`) and a program
LOADs; U1 block reads on both sides of cylinders 0 to 79 come back as the D81 has them, with the head on the right
cylinder, and track 81 is refused; a SAVE writes back (`to_d81`); write protect (CIA PB6 as the DOS reads it, and
`26, WRITE PROTECT ON`); /DISK CHANGE (CIA PA7) low from an eject and a new disk's directory read; the jumpers make
it device 10; a state saved mid-LOAD carries on to the same bytes, and two drives driven alike stay identical.
`src/cores/c64/tests/c64_disk_tests.cpp` uses it in a C64: a D81 built there reads back as written, and its directory
lists and a program LOADs and RUNs.

**Fault found by the tests (2026-12-22): the drive hung at power-on with a disk in.** Its DOS writes a restore to the
WD1772 and then waits for BUSY to rise (`BIT $6000 / BEQ`, $CBF5 in 318045-02). With the head already at track 0
the controller ended the restore as it was written, so BUSY never rose and the DOS waited for ever: the drive
answered nothing until reset with the disk out. The 1581 now has the WD1772 keep BUSY 32 microseconds for a Type I
command with nothing to do (`Wd1772::set_type1_commit_us`, off for the other machines).
