<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple Desktop Bus

The bus that keyboards and mice share from the Apple IIGS and the Macintosh SE on.

- `adb_device`: a device, a whole transaction at a time. `AdbMouse` (one button, address 3) and `AdbKeyboard` (the
  Apple Keyboard, M0116, address 2): their reports, register 3 with its changes of address and handler, and service
  requests. It knows nothing of the computer, so another machine's bus controller can use it.
- `adb_transceiver`: the Macintosh SE's (and II's) chip between the bus and a 6522's shift register. Two state lines
  choose a command, the first or the second data byte, or idle; the chip clocks each byte.

## Origin

- The devices: ported from MAME's `bus/adb/adbhle.cpp` and `adbhlemouse.cpp` (R. Belmont, Olivier Galibert).
- The transceiver: ported from `macadb.cpp` as it was in MAME 0.200 (R. Belmont).
- Both are BSD-3-Clause; see `THIRD-PARTY-NOTICES.md`. The bus's times are Apple's (*Guide to the Macintosh Family
  Hardware*).

## By what it does, not by its program

The transceiver is a PIC 1654S with its own ROM (342S0440-B, SHA-1 4a35a44605073ae6076a0292e2056ee4d938d1bd). Vitrine
has no copy, so what it does is modelled, checked against the SE's ROM, which finds both devices with it, moves their
addresses about and types. The bus itself is not a signal here: a transaction takes its right time, and no more.

- The clock's low half is short (40 of 200 microseconds). The SE's ROM turns the 6522 round soon after the eighth fall,
  so a longer one loses the last bit. The real chip's own figure is not known.

## Held keys

A reset makes the keyboard forget what it reported, so a key held through one is reported again: the Macintosh Classic
looks for four of them soon after its ROM has reset the bus. That ROM goes back to idle after its Talk without fetching
the answer, and the transceiver then sends it as it sends a poll's. The SE's ROM never does that, so this part is
inferred from the Classic's.

## Not modelled

- Collisions between two devices at one address, and activators.
- Keyboards after the M0116, and mice of more than one button or 100 counts to the inch.

## Tests

`tests/adb_tests.cpp`, tag `[adb]`.
