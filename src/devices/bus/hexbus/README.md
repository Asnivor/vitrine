<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Hexbus

Texas Instruments' Hexbus, the serial bus of the CC-40, the TI-99/8 and their disk drives, printers and modems: four data
lines, HSK (handshake) and BAV (bus available). Every line is open collector.

| File | What | From |
|---|---|---|
| `hexbus.h` | The lines, and who pulls them | our own |
| `oso.*` | "Oso", the TI-99/8's chip: it sends and takes whole bytes | MAME `src/devices/bus/ti99/internal/998board.cpp` (LGPL-2.1-or-later) |
| `tp0370.*` | The devices' chip, the TP0370 or 1052911: it takes half a byte, holds the bus and asks for an interrupt | MAME `src/devices/bus/hexbus/tp0370.cpp` (BSD-3-Clause) |

- `HexbusOso::tick()` is one cycle of the console's processor; the chip has to be ticked while anything is on the bus.
- A device lets go of the data lines as it lets go of the handshake. MAME's keeps driving its last half byte, which here spoiled the
  next message's address.

Used by `src/cores/ti998` and `src/devices/storage/drives/hx5102`. Tests: `tests/hexbus_tests.cpp`.
