<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Altair 680b

MITS' Altair 680b (1975). How it works, what runs and what is open: [`docs/altair680.md`](../../../docs/altair680.md).

| File | What it is |
|---|---|
| `altair680.cpp` | The whole machine: memory, the 6850 with its terminal, tapes of S-records put into the memory, and the core's factory |

The processor is `devices/cpu/m6801` as a 6800. The terminal is `cores/shared/h19_console.h`, its line
`cores/altair/acia_port`.

## Where it comes from

Written for Vitrine from what the monitor and BASIC do when they are run; the memory map and the clock are from MAME's
`src/mame/mits/mits680b.cpp` (BSD-3-Clause, Miodrag Milanovic and Robbbert).
