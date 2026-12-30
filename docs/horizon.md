<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# North Star Horizon (`horizon`)

**Status:** starts North Star DOS 5.2 and CP/M 2.2 from double density disks, and the single density DOS disks (2.0 to
5.1S) with the older controller chosen; runs North Star BASIC and writes to its disks. Not there: the hard disk, the floating point board, the second serial port and the parallel port.

North Star's computer of 1977: a Z80 at 4 MHz on an S-100 motherboard that already has the serial and parallel ports,
the company's own 5.25-inch disk system in the same box, and a top of real wood. It has no monitor ROM and no front
panel: switched on, it reads its system from the disk in drive 1.

## The machine

| Address | |
|---|---|
| 0000-E7FF, EC00-FFFF | RAM |
| E800-E8FF | the disk controller's PROM; a reset jumps there |
| E900-EBFF | the disk controller, which is only ever read (`northstar_mdsad`'s README) |

| Port | |
|---|---|
| 02, 03 | the left serial port (an 8251): the terminal's data and status |
| 04, 05 | the right serial port: nothing is on it |
| 00, 01, 06 | the parallel port and the motherboard's own register: not there |

The terminal is Heath's H19 (`H19Console`), which the Altair and the SWTPC use too; it is switched on first. The serial
port is not an 8251 to the last bit: it has the two status bits the systems ask for, and takes and gives a character in
the time 9600 baud allows.

**The disks** have ten hard sectors a track and 35 tracks: 256 bytes a sector in single density (89,600 bytes an
image), 512 in double (179,200), and both sides in "quad" (358,400). Images are `.nsi`. The controller is North Star's
double density MDS-A-D. Its PROM only starts a double density disk: with a single density one it looks for a boot
sector further in and waits for ever, as the real one does. Single density disks of programs and data are read and
written once a double density DOS is up (`LI 2`).

The `controller` setting changes it for the older single density MDS-A, whose PROM and registers are different: the
single density DOS disks are written for that one and start with it. It doesn't read double density disks.

## Using it

Put a system disk in drive 1; the machine starts from it by itself.

- **North Star DOS** (`nsdos52q` and the like): its prompt is `+`. `LI` lists the disk (`LI 2` the second drive),
  `GO BASIC` starts BASIC (`BYE` leaves it), `CR name blocks` makes a file, `GO name` runs a program.
- **CP/M** (`n2212_64`, `xitancpm`): the usual `A>`.

The DOS and BASIC know only capitals, so the keyboard starts with its capitals lock on.

## Firmware

`horizon.prom`: the controller's 256-byte PROM (MAME's `s100_nsmdsad`, `dpgm.9d`), and the H19's three ROMs.

## Tests

- `src/cores/horizon/tests/horizon_tests.cpp` (local disks from MAME's `horizon` list): DOS 5.2 and BASIC, a file made
  on the disk and the image written back, a single density disk listed from drive 2, CP/M 2.2.
- `src/devices/storage/floppy/controllers/northstar_mdsad/tests/`: the controller and the images.
- `tests/roms/horizon/`: our own program in the PROM's place, which tries the RAM and the controller's status and
  sends back what is typed.

## Sources

SIMH's `AltairZ80/s100_mdsad.c` by Howard M. Harte (MIT licence) for the controller; MAME's `horizon` software list
for the disks and its `s100_nsmdsad` set for the PROM (its own driver for the machine isn't working); the PROM's code.

## Open items

In the issue tracker, under [`core: horizon`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+horizon%22).
