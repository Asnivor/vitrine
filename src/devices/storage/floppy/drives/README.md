# Floppy drives

## Holds

- `floppy_drive.h`: `FloppyDriveProfile` and `FloppyDrive`, including motor, spin-up, rotation, index, head and step state.
  `tracks_per_pulse` is for a board that makes two steps of each pulse, so that software for 40 tracks finds them in a
  drive of 80 (the Epson QX-16's).
- `floppy_drive.cpp`: drive timing, clocking, stepping and state synchronisation.

- [`sony35/`](sony35/README.md): Apple's variable-speed 400K and 800K Sony drives.
- [`twiggy/`](twiggy/README.md): the first Lisa's 5.25" drive.

## Used by

The drive is used by amstradcpc, atom, bbcmicro, cgenie, dragon, einstein, electron, enterprise, msx, mtx, mz, oric,
sorcerer, svi, samcoupe, trs80, ti99, lynx, x68000 and zxspectrum disk configurations.

## Where it comes from

`floppy_drive.h` and `floppy_drive.cpp` are Vitrine-owned code.

## Tests

There is no dedicated drive test file. Drive timing and state are exercised through the uPD765, WD1772, WD1793 and
Disk II suites, whose Catch2 tags include `[floppy][upd765]`, `[floppy][wd1772]`, `[floppy][wd1793]` and
`[apple2][disk2]`.
