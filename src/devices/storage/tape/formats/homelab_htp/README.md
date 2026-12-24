<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# HomeLab tapes (.htp)

The bytes of a cassette of the HomeLab 2, 3 and 4, the BraiLab and the Aircomp-16, as the machine sends them:

- 256 zeros and A5h;
- the name, up to a zero;
- the address and the length, low byte first;
- the memory, and the sum of its bytes;
- a zero, or the zeros and A5h of another file, which the same LOAD reads too.

Files are found cut off at the end. The tape then gets the missing bytes as zeros, a sum that fits and the last zero, so
that the machine finishes; a wrong sum is left as it is.

A bit has eight cells of 187 µs, the highest bit of a byte first: three quiet ones, one with a pulse if the bit is a one,
three quiet ones, and a pulse. So a bit lasts 1.5 ms, and 1 KB 12 seconds.

## Where it comes from

Written for Vitrine from what the ROMs do: the HomeLab 3 writes these cells (06C9h), and reads them by the time to the
second edge (067Ch); the HomeLab 2 writes the same bits with narrower pulses (055Ch) and looks for a pulse in the 1.2 ms
after the last one (0585h). The file's layout agrees with MAME's quickload (`src/mame/homelab/homelab.cpp`, BSD-3-Clause,
read for facts).

## Tests

`tests/homelab_htp_tests.cpp`. That the machines' ROMs read the tape is tested with the core (`src/cores/homelab/tests/`).
