<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Saturn's SCU

Sega's System Control Unit: the bridge between the SH-2s' bus, the cartridge's ("A") and that of the video and sound chips ("B").
`SaturnScu<Link>` has

- the interrupts of the picture, the timers, the sound, the manager, the pads, the transfers and the VDP1, each with its level and vector, for the
  first SH-2;
- three levels of transfers, started at once or by one of the interrupts, plain or from a list in memory. The data move when a transfer starts, and
  the buses are taken until its time is over (`busy_until()`);
- two timers, by the line and within the line;
- `ScuDsp`, a processor for geometry with six things at once in an instruction, at half of the SH-2's clock.

The next long word is read while the last is written, so the slower of the two buses sets how long a transfer takes.

Ported from Ymir @ d82da4045e `hw/scu` (GPL-3.0-only). Ymir's transfers take no time; the clocks here are Mednafen's
(beetle-saturn-libretro @ 863e8760cc `mednafen/ss/scu.inc`, GPL-2.0-or-later). `[saturn_scu]` tests it.
