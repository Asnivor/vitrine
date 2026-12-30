<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Epson RTC-4513

A clock of sixteen registers of four bits, in the Super Nintendo's Far East of Eden Zero.

## Where it comes from

ares' `ares/sfc/coprocessor/epsonrtc` (ISC), commit 620acad1fa. Rewritten.

## The model

- The registers are kept by the cartridge's battery. From an empty one it begins on the first of January 1995, and it goes by the console's time: a
  recorded session is the same each time.
- Digits that aren't decimal go on as they do in the chip.
- The alarm sets its flag; the pin leads nowhere in the cartridge. ares lets the shortest periods last for a part of the second only; here
  they come as often as the data sheet says.

Tests: `[rtc4513]`.
