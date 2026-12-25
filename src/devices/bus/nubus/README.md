<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NuBus

The expansion bus of the Macintosh II family, as far as a card needs it. Each slot, `$9` to `$E`, has 16 MB at
`$Fs000000`; a card names itself and its drivers in a **declaration ROM** that ends at the top of its slot, on any of
the four byte lanes. `nubus_declaration_rom` lays such a ROM out as the bus shows it, and the other functions take
bytes, words and longwords from the lanes.

The cards are devices of their own: `devices/video/toby` and `devices/video/mdc824`. A machine decodes the slot, keeps
the interrupt lines, and gives a bus error for an empty slot, which is how the Slot Manager finds the cards.

**The byte lanes are from** MAME's `src/devices/bus/nubus/nubus.cpp` (BSD-3-Clause, R. Belmont).

**Not modelled:** cards that take the bus themselves, block transfers, and the bus's own 10 MHz timing (a machine adds
a fixed wait).

**Tests:** `tests/nubus_tests.cpp`.
