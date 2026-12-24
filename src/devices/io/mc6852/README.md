<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MC6852 (Synchronous Serial Data Adapter)

Motorola's synchronous serial chip. In the Victor 9000 (Sirius 1) it feeds the loudspeaker's codec, a bit at a time.

## Origin

Ported from MAME's `src/devices/machine/mc6852.cpp` by Curt Coder (BSD-3-Clause; `licenses/MAME-mc6852-BSD-3-Clause.txt`)
and completed from Motorola's data sheet: the interrupt line with its three enables, which MAME leaves out, and status
bits that follow the queues.

`clock_transmitter()` gives the line's next bit, the lowest of a byte first; `clock_receiver()` takes one.

Not modelled: words of 6 or 7 bits, parity, the two-character and external sync modes, CTS and DCD, the pulse of SM/DTR.

## Tests

`tests/mc6852_tests.cpp`: the order of the bits, the queue and its status, the underflow, the interrupt, the receiver.
