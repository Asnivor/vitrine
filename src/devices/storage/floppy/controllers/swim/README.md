<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# SWIM

Apple's SWIM (344S0062, the first of the name): the disk controller of the Macintosh SE/30, IIx, IIcx, IIci and LC. It
starts as an [IWM](../iwm/README.md), which `Swim` holds. Four writes to the mode register with bit 6 as 1, 0, 1, 1 turn
it into the ISM, whose eight registers are its data, marks, CRC, sixteen parameters, phase lines, setup and mode.

- **Reading.** The time between two reversals is compared with limits that the parameters give, by whether the one
  before was short or long. One that could be either waits for the next. The first 64 short ones after the start set a
  correction for the disk's speed, for each of the head's two directions. Then come the bits, the mark that starts the
  bytes, and the CRC.
- **Writing.** Each data bit becomes one or two times, of a half or a whole bit, by two of the parameters.
- **The FIFO** has two places. A mark, a CRC that came out right, and errors show in the handshake register; the error
  register keeps the first error until it is read.

The drive is the IWM's `IwmDrive`; reversals that don't fall in its cells go to it by `write_flux`. Times are in clocks of
FCLK, and it runs lazily, as the IWM does.

## Origin

MAME `src/devices/machine/swim1.cpp` and `swim1.h` (Olivier Galibert, BSD-3-Clause), with the parts it shares with the
IWM taken from ours.

## Not modelled

- The write precompensation (the late and early parameters), which a disk of perfect cells has no need of.
- The DAT1BYTE and HDSEL pins: these Macintoshes have them unconnected.
- The SWIM2 and later.

## Tests

`tests/swim_tests.cpp`, tag `[swim]`: the switch, the FIFO, and a 1.44 MB disk read and written through a SuperDrive.
