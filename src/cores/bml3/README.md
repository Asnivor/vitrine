<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Hitachi Basic Master Level 3

The Mark 5 (MB-6892, 1983), the last of the Level 3s that began in 1980. How it works, what runs and what is open:
[`docs/bml3.md`](../../../docs/bml3.md).

| File | What it is |
|---|---|
| `bml3.cpp` | The machine: memory, devices, the keyboard's counter, the disk interface, and the core's factory |
| `video.cpp` | The picture: the HD46505 and what a byte of the memory shows |
| `keyboard.cpp` | The keys and their numbers |
| `tape_line.cpp` | The two tones between the cassette and the ACIA, both ways |

The processor is `devices/cpu/m6809`, the CRTC `devices/video/crtc6845`, the ACIA `devices/io/mc6850`, the PIA
`devices/io/mc6821`, the disk controller `devices/storage/floppy/controllers/wd1772` as a WD1791 with its bus inverted
(Fujitsu's MB8866), and the `.l3` files `devices/storage/tape/formats/l3_tape`.

## Where it comes from

Written for Vitrine from Sasaji's notes on the Mark 5, from what the ROMs do when they are run, and from facts in MAME's
drivers (`src/mame/hitachi/bml3.cpp` and `src/devices/bus/bml3`).

## Tests

`tests/bml3_tests.cpp`; those marked `[local]` need the ROMs, and some the games and disks, of `tests/data/local`.
