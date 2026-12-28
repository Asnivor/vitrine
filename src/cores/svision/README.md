<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Watara Supervision

The whole handheld, in `svision.cpp`: memory, registers, timer, the copy to the video RAM and the cartridge's banks. The screen
and the sound are devices of their own (`devices/video/svision_lcd`, `devices/sound/svision_sound`). How the machine works
and where that is known from is in [`docs/svision.md`](../../../docs/svision.md).

Tests: `tests/` (`[svision]`), and the test ROM in `tests/roms/svision`.
