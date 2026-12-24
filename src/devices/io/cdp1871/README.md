<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# RCA CDP1871

The keyboard encoder of the COMX-35: it scans 88 contacts, a step each machine cycle, and gives ASCII codes with a DATA
AVAILABLE and a REPEAT line.

## Where it comes from

Written for Vitrine from RCA's datasheet. The codes were checked against the table in MAME's
`src/devices/machine/cdp1871.cpp` (BSD-3-Clause, Curt Coder), as behaviour; no code was taken.

## Tests

`tests/cdp1871_tests.cpp` (`[cdp1871]`): the codes, a key's life from found to let go, two keys at once, and the state.
