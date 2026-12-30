<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Bandai Super Vision 8000

A console of 1979 in one file, `sv8000.cpp`. What it does, how it was checked and what is open is in
[`docs/sv8000.md`](../../../docs/sv8000.md).

The picture is `src/cores/shared/vdg_screen.h` with AMI's S68047 (`src/devices/video/mc6847/`), the sound
`src/devices/sound/ay3891x/`. `tests/` has `[sv8000]`, which needs the cartridges.
