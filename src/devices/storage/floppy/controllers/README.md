# Floppy controllers

This folder groups floppy-controller implementations and their readmes.

- [`agat840/`](agat840/README.md): the Agat's 840K controller, two 8255s and an MFM coder that a 6502 drives a byte at a time.
- [`disk2/`](disk2/README.md): Apple Disk II/IWM and its quarter-track, motor and weak-bit behaviour.
- [`f011/`](f011/README.md): the Commodore 65's CSG 4171-F011, with its 512-byte buffer.
- [`i8271/`](i8271/README.md): Intel 8271 controller used by Acorn and BBC Micro machines.
- [`iwm/`](iwm/README.md): Apple's IWM, for the Macintosh (and, in time, the Apple IIGS).
- [`swim/`](swim/README.md): Apple's SWIM, an IWM that also reads and writes MFM (the later Macintoshes).
- [`lisa_fdc/`](lisa_fdc/README.md): the Apple Lisa's controller: a 6504 with an IWM, or with a Disk II's sequencer.
- [`k1801vp128/`](k1801vp128/README.md): the Soviet 1801VP1-128 of the Elektronika BK, a coder of MFM words without commands.
- [`rx01/`](rx01/README.md): DEC's RX11 with its two RX01 8-inch drives, the DVK-2's disks.
- [`kmd/`](kmd/README.md): the КМД of the later DVKs, which moves whole files between the disk and memory by itself.
- [`upd765/`](upd765/README.md): NEC uPD765 family controller used by CPC and PC-compatible-style disk hardware.
- [`tms9909/`](tms9909/README.md): Texas Instruments TMS9909, told each disk's format by the program (the Powertran Cortex).
- [`wd1772/`](wd1772/README.md): Western Digital 1772 controller used by several 8-bit machines.
- [`wd1793/`](wd1793/): Western Digital 1793 controller implementation; it has no README yet.

The controllers are used by amstradcpc, apple2, atom, bbcmicro, bk, c65, cgenie, dragon, electron, enterprise, msx, mtx, mz, oric,
pcw, samcoupe, sorcerer, svi, ti99, trs80, vic20, x68000 and zxspectrum machine configurations.

Tests are in `src/devices/storage/floppy/tests/` (WD1772, WD1793 and uPD765 suites) and
`src/devices/storage/floppy/controllers/disk2/tests/disk2_tests.cpp` ([apple2][disk2]). Their source and README headers
are the source of origin details.
