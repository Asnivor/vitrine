<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Applix 1616

| File | What it is |
|---|---|
| `applix.*` | The machine: the 68000's bus, latches, sound, input and tape |
| `video.*` | The 6845's picture |
| `disk_card.*` | The disk card: a Z80, a WD1772 and two drives |
| `keyboard_line.*` | The serial line of the XT keyboard |

- Origin: Vitrine's own, from Applix's manuals and MAME's driver (Robbbert, BSD-3-Clause).
- Not there: the SCSI hard disk, the mouse, anything on the serial ports.
- Tests: `tests/applix_tests.cpp` (`[applix]`). Document: `docs/applix.md`.
