<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# DREAM 6800

Michael Bauer's computer to build, from Electronics Australia (1979). How it works, what runs and what is open:
[`docs/dream6800.md`](../../../docs/dream6800.md).

| File | What it is |
|---|---|
| `dream6800.cpp` | The whole machine: memory, the 6821 with the keypad and the cassette, the picture, the speaker, programs put into the memory, and the core's factory |

The processor is `devices/cpu/m6801` as a 6800, the 6821 `devices/io/mc6821` (`Pia6821`).

## Where it comes from

Written for Vitrine from what CHIPOS does when it is run and from MAME's driver (`src/mame/ausnz/d6800.cpp`,
BSD-3-Clause, Robbbert), from which the 6821's lines, the keypad's wiring and the way the cassette's tones are told
apart are ported. That the processor is halted for whole lines of the picture is this core's reading of MAME's figure.
