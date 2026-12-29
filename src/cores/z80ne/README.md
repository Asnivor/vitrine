<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Z80NE core (`z80ne`)

Nuova Elettronica's Z80NE (Italy, 1979), the computer readers of the magazine built from kits card by card, with the
MAME driver `src/mame/ne/z80ne.cpp` (BSD-3-Clause, Roberto Lavarone, at the commit in `licenses/sources.json`) and
z80ne.com's articles and listings as references.

- `z80ne.cpp`, `z80ne.h`: the five models, the memory maps of each (56K and the boot EPROM's shadow at 0000-03FF,
  the 16K BASIC, the video RAM), the ports, the frame, the media bay, debug services and savestates.
- `panel.cpp`, `panel.h`: the LX383/384 hexadecimal keypad and its eight multiplexed seven-segment digits, drawn as
  the first model's picture.
- `video.cpp`, `video.h`: the LX388 video card (MC6847, 32 x 16 characters at EC00) and the LX529 graphics card
  (SY6545, four planes of video RAM, Z80 PIOs, attributes, cursor, beeper).
- `cassette.cpp`, `cassette.h`: the LX385 cassette interface: the AY-3-1015 / CDP1854 UART and the tone modulation
  at 300, 600 and 1200 baud, both ways.
- `floppy.cpp`, `floppy.h`: the LX390 floppy interface: the FD1771 at D0-D7, four 5.25-inch drives, IMD/DMK disks.
- `keyboard.cpp`, `keyboard.h`: the LX387 keyboard with its KR2376 encoder in the real Italian rows.
- `tests/z80ne_tests.cpp`: the core's Catch2 tests (`[z80ne]`, the real firmware and media as `[local]`).

The full documentation is in `docs/z80ne.md`.
