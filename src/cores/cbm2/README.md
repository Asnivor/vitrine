<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Commodore CBM-II core

The core for Commodore's CBM-II range: B128, B256, CBM 610/620, B128-80HP, CBM 710/720 and the
40-column VIC-II P500. It is built around `devices/cpu/m6502`'s 6509 variant, `devices/io/mos6525`,
`devices/video/crtc6845`, `devices/video/vic2`, `devices/io/cia6526`, `devices/sound/sid` and
`devices/io/mos6551`. See `docs/cbm2.md` for the hardware model, firmware table, tests and open items.

- `machine.*`: the board, memory maps, chips, serial printer, keyboard matrix scan, IEEE-488 wiring and video renderers.
- `media.*`: D64/D80/D82 images and the DOS-level IEEE-488 device 8.
- `keyboard.h`, `osk.cpp`: the keyboard matrix and the on-screen keyboard layout.
- `cbm2.cpp`: the core contract, settings, controller, media bay and debug services.
