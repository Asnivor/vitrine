// SPDX-License-Identifier: GPL-3.0-or-later

# RC2014

RFC2795's RC2014 (core id `rc2014`): the Z80 computer people build from kit modules, in four models
(`classic`, `mini`, `pro`, `zed`). Its screen is a serial terminal, 80 by 24 characters at 115,200 baud.

- `rc2014.h/.cpp`: the machine, the factory, the media, the picture and the input.
- `memory.h/.cpp`: the RAM and ROM modules and their paging (the Classic and Mini II, the pageable ROM, the Zed's
  512K ROM/RAM module), and an Intel HEX reader for the factory ROMs kept as text.
- `serial.h/.cpp`: the RC2014 Serial I/O module (68B50 ACIA) and Dual Serial module (SIO/2, through
  `devices::Z80Dart`'s asynchronous registers), with the line's timing and the terminal's flow control.
- `modules.h/.cpp`: the optional TMS9918A card, YM2149 sound card (through `devices::Ay3891x`), digital I/O module
  and DS1302 real-time clock.
- `tests/`: unit tests, the test ROM's cases and `[local]` tests with the real ROMs and cards.

The terminal is `devices/terminal/ascii_terminal` with its ANSI (VT100) type and `cores/shared/terminal_keyboard.h`.
The design, settings, media, firmware and open items are in [`docs/rc2014.md`](../../../docs/rc2014.md). The port map
and the memory modules follow MAME's `rc2014.cpp` and its `bus/rc2014` modules (BSD-3-Clause, Miodrag Milanovic);
see `THIRD-PARTY-NOTICES.md`.
