<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Atari Lynx's chips and cards

`Suzy` draws the sprites and does arithmetic, `Mikey` has the timers, the four voices, the picture, the interrupts and the serial line, and
`LynxCartridge` is what goes in the slot. The 65C02 inside Mikey is [`M6502`](../../cpu/m6502/README.md), which the core steps: it asks Mikey for the
bus time that refresh and picture take, and gives Suzy what is left when the processor sleeps. A tick is one of the 16 MHz clock.

| File | What |
|---|---|
| `suzy.cpp` | the registers and the arithmetic |
| `suzy_timing.cpp`, `suzy_ticks.h` | the sprites, and how long each step of them takes |
| `mikey.cpp` | the timers, the voices, the picture, the interrupts, the card's lines |
| `mikey_uart.cpp` | the serial line |
| `cartridge.cpp` | pages, spare banks, EEPROM, battery RAM; the headers; the loader's cipher |

**Ported from** [Gearlynx](https://github.com/drhelius/Gearlynx) (GPL-3.0-or-later, Ignacio Sanchez).

**Different from Gearlynx:** the sound goes out as steps to the band-limited synthesizer. A bare image's special cards are known by a table of
23 checksums. The loader is deciphered here, so the console's ROM isn't needed.

**Left out:** the other end of the serial line (it hears only itself), EEPROMs larger than the 93C46, cards with an SD slot, the LNX2 format.

**Tests:** `tests/atari_lynx_tests.cpp`.
