<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Pyldin-601

The `pyldin` core: the Pyldin-601 and 601A in one file, `pyldin.cpp`. It is built from the shared 6800
(`devices/cpu/m6801`), the 6845 (`devices/video/crtc6845`), the uPD765 on a `Upd765Station` and a `MatrixKeyboard`
whose keys go through the machine's own key ROM.

The memory map, ports and key wiring follow MAME's `src/mame/pyldin/pyl601.cpp` (BSD-3-Clause, Miodrag Milanovic,
Robbbert). See `docs/pyldin.md`.
