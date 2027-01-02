<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# AT29C010A

Atmel's AT29C010A: 128K of flash memory for 5 volts, written in pages of 128 bytes that the chip erases by itself. The
Jaguar's Memory Track cartridge keeps the discs' saves in one.

| File | What it is |
|---|---|
| `at29c010.*` | the chip |
| `tests/` | a page written and polled, the IDs, protection, erasing everything, a state within a write |

Vitrine's own code, from the data sheet's command table; nothing is ported.

- **Commands** come after the unlock cycles, AA at 5555 and 55 at 2AAA, at 5555: A0 begins a page, 90 shows the maker (1F)
  and the chip (D5), F0 goes back to reading, 80 and then 10 (unlocked again) erases everything.
- **A page** takes up to 128 bytes, each within 150 microseconds of the last. Then the chip writes it, in 10 milliseconds (the
  longest that the data sheet allows); bytes that weren't loaded are left erased.
- **While it writes** each read gives the last byte with its top bit turned over, and bit 6 changes with every read.
- **Protection:** from the first A0 on, a page is taken only after another. The chip keeps that without power; here it lasts as
  long as the session.

Not emulated: turning the protection off again, and the boot blocks' lock.
