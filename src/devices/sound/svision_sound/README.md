<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Watara Supervision sound

The sound part of the Supervision's chip: a square wave on each side, noise, and samples of four bits that it fetches from the
bus by itself. Each side's channels are added and cut at 15. The machine calls `tick()` for every clock with a function that
reads a byte of the sample, and `length_tick()` every 65,536 clocks.

Our own code, written from Kevin Horton's measurements ("Supervision Reverse Engineering Notes", V4.00, 2011). Where those
differ from MAME and Potator is in [`docs/svision.md`](../../../../docs/svision.md).

Tests: `tests/` (`[svision_sound]`).
