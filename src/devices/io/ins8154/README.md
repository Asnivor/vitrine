<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# National Semiconductor INS8154

A "RAM I/O" chip: two ports of eight lines, each line an input or an output of its own, written and read whole or a
line at a time. Perkins Engineering's Blue RAM boxes for the Bally Astrocade have one, whose port B carries the
cassette recorder's signal (`src/cores/astrocade`).

Written from the data sheet's register table; the addresses agree with MAME's `ins8154.cpp`, from which nothing was
copied. Not modelled, since the Blue RAM doesn't use them: the strobed input and output modes of port A, the interrupt
output, and the 128 bytes of RAM.

`tests/ins8154_tests.cpp`: directions, whole ports, single lines and a state.
