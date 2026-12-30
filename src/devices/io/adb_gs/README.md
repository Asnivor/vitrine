<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple Desktop Bus devices

A keyboard and a mouse for the one-wire bus of the Apple IIGS and the later Macintoshes, at the level of the wire: the
machine passes every edge the host makes, and the devices time them, answer Talk, take Listen, hold the line for a
service request and notice when two of them answer at once.

- `AdbGsDevice` has the protocol: attention, sync, commands, register 3 (address and handler), reset.
- `AdbGsKeyboard` sends the key transitions of register 0, two at a time, and register 2's modifiers. Keys are the Apple
  keyboard's codes; what the layout is, is the machine's business. The Reset key's code (`$7F7F`) always goes in a
  packet of its own.
- `AdbGsMouse` sends its movement and button, up to 63 counts each way at a time.

- `AdbPippinPad` is the Bandai Pippin's pad: a mouse of two buttons (its shoulder buttons), and with handler 46h four bytes
  with all thirteen buttons.

Time is in microseconds. The bus calls `line_changed()` on every edge and `run_to()` at `next_event()`.

**Ported from** MAME's `src/devices/bus/adb/adbhle.cpp`, `adbhlekeyboard.cpp` and `adbhlemouse.cpp` (BSD-3-Clause,
R. Belmont and Olivier Galibert). The pad is from its `adbhlepippin.cpp`.

**Different from MAME:** a report's first byte is the older transition, as Apple's description of register 0 has it.

**Left out:** the keyboard's lamps, and handlers other than the two devices' own. The real keyboard's microcontroller
(MAME's `a9m0330.cpp`) needs a ROM this project does not have.

The Macintosh SE has its own, written at the same time (`../adb/`): the two are to be joined.

**Tests:** `tests/adb_gs_tests.cpp`.
