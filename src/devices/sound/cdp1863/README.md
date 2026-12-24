<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# RCA CDP1863

An 8-bit programmable tone generator: a clock, a fixed prescaler (4 on the CLK1 pin, 8 on CLK2), a divider by the latch
plus one, and a divider by two. The VIP's VP-595 Simple Sound board has one and the VP-550 Super Sound board two. The
CDP1864 video chip has the same divider inside, with 32 in front of it.

`Cdp1863` gives its edges to the machine's `StereoSynth` at the machine clock each falls on, timed in 65536ths, because
the boards have crystals of their own.

## Where it comes from

Written for Vitrine from RCA's datasheet. The frequencies were checked against MAME's `src/devices/sound/cdp1863.cpp` and
`cdp1864.cpp` (BSD-3-Clause, Curt Coder), as behaviour; no code was taken. Two things differ from MAME: the counter goes
on while the output is off, and a new latch value waits for the counter's next reload.

## Tests

`tests/cdp1863_tests.cpp` (`[cdp1863]`): the frequency heard over a second, silence with the output off or no clock, and
the state.
