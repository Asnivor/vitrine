<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Z 1013 programs (.z80, .z13, .tap)

"Headersave": 32 bytes with the load, end and start addresses, the kind and a name of 16 characters, then the memory.
Some newer software comes as a `.tap` of the KC 85 family: a "KC-TAPE by AF" heading, then numbered records of 128
bytes. Both are read here.

Vitrine's own; it was in the `z1013` core.
