<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Risc PC and A7000

Core `riscpc`. The machines after the Archimedes: an ARM with 32-bit addresses, the IOMD memory and I/O controller, and
VIDC20.

## Machines

| Model | Year | Processor | Memory | Video memory | RISC OS |
|---|---|---|---|---|---|
| Risc PC 600 (`rpc600`) | 1994 | ARM610, 30 MHz | 8 MB | 1 MB | 3.50 |
| Risc PC 700 (`rpc700`) | 1995 | ARM710, 40 MHz | 8 MB | 1 MB | 3.60 |
| A7000 (`a7000`) | 1995 | ARM7500, 32 MHz | 4 MB | none | 3.60 |
| A7000+ (`a7000p`) | 1997 | ARM7500FE, 48 MHz | 8 MB | none | 3.71 |

These are a core of their own and not models of `archimedes`: IOMD, VIDC20 and the 32-bit ARMs share nothing with MEMC,
VIDC1 and IOC but their purpose.

**Not there:** the StrongARM card (an interpreter can't run 200 MHz at the machine's speed), the PC card, expansion
cards, the network, and the A7000+'s floating-point unit (RISC OS uses its own emulator of one).

## Settings

- `model`; `rom` (RISC OS 3.50, 3.60, 3.70, 3.71, 4.02 or 4.39, no older than the model's own); `ram`; `vram`; `cdrom`.
- Cosmetic: `monitor`, a multiscan that takes every mode or Acorn's AKF18.

## Media

| Slot | Files |
|---|---|
| Floppy disk | ADF (ADFS D and E 800 KB, F 1.6 MB), APD, JFD, HFE and HxC streams, IPF, SCP |
| Hard disk | HDF and raw images (with or without a 512-byte header), CHD |
| CD-ROM | ISO, CUE, CHD |

`vitrine-cli media create adfs-hard-disk new.hdf --size 100` makes a hard disk that is formatted already (an
Archimedes with IDE takes it too). The media tool
in the program offers the same.

**The first start** takes about five seconds longer. A machine whose CMOS memory has never been filled comes up at the
Supervisor, without colours; its owner would switch it on once with Delete held, which puts Acorn's settings in, then tell it how many
hard disks it has and start it again. The core does that by itself. The CMOS memory is saved with the machine, and at each switching
on or reset the number of hard disks in it is made that of the ones fitted: ADFS waits a minute for a disk that isn't there. Without
one, starting from disk is switched off as well, as RISC OS 3.60 and 3.71 stop with a message when they can't.

RISC OS is in ROM and starts at its desktop. A floppy disk's game starts by itself, as on the Archimedes; the files of a hard
disk or a CD open with a click on the drive's picture and a double click.

## Tests

`[riscpc]` has the machine, IOMD and VIDC20; `[arm32]` the processor; `[ps2_mouse]` the mouse. Those that say "(local)"
want the ROMs in `tests/data/local/firmware/riscpc`.

`tests/roms/riscpc` is a test ROM of our own, with a case for each model: DRAM and VRAM, the cache and the translation table,
six depths of colour, both kinds of sound, timers, the keyboard and the mouse. It is 16K, which the core takes because a chip
smaller than its socket shows there again and again.

## Open items

In the issue tracker, under [`core: riscpc`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+riscpc%22).
