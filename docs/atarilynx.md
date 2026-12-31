<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Atari Lynx (`atarilynx`)

The colour handheld that Epyx designed and Atari sold from 1989, and the smaller Lynx II of 1991. Camputers' home computer is another core:
[lynx.md](lynx.md).

## Models

| Model | Processor in Mikey | Sound |
|---|---|---|
| Lynx (`lynx`) | 65SC02 | one speaker; the four voices together |
| Lynx II (`lynx2`) | 65C02 with the bit instructions | stereo, which some games use |

Both have 64K of RAM, Suzy (sprites and arithmetic) and Mikey (timers, sound, the picture, the serial line): see
[their README](../src/devices/soc/atari_lynx/README.md). The picture is 160 by 102 dots, 16 of 4096 colours.

The boot ROM isn't needed (`docs/firmware.md`). Without it, or with "Start-up" off, the core deciphers the card's loader itself, as the ROM
does, and starts it in the state in which the ROM leaves the console. The two routines of the ROM that loaders call (choose a page of the
card, and decipher more) are ours then. All 107 cards of the local set decipher with a right checksum.

A frame here is always 105 lines of 159 microseconds, 59.9 a second. Games set the timers themselves, and some have pictures at 75 or 50 a second:
each frame then shows the last whole one.

## Cards

| File | |
|---|---|
| `.lnx` | with a header, which gives the page's size, the rotation and the EEPROM |
| `.lyx`, `.bin` | the bare ROM; the few cards that need more said are known by their checksum |
| `.o` | a program for the memory, with "BS93" in its head |

An EEPROM (93C46 to 93C86, of words or of bytes) or a battery's RAM is saved by card.

## Playing

The arrow keys, X for A, Z for B, 1 and 2 for Option 1 and 2, Return for Pause; or a gamepad, with the options on its shoulder buttons.

Klax, Gauntlet, Raiden, NFL Football, Lexis and Centipede are played with the console on its side. The picture is then turned upright, and the cross
goes by the picture as it is seen. "Held" chooses by hand.

Option 1 with Pause starts most games again; Option 2 with Pause turns the picture upside down for left-handers in those that offer it.

**Settings:** the slow panel (games that show something in every other picture need it), the volume.

## Open items

In the issue tracker, under [`core: atarilynx`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+atarilynx%22).

## Checked

- `tests/roms/atarilynx`, a program of our own on both models: the RAM, Suzy's arithmetic, the timers, collisions, the serial line, packed, scaled,
  stretched and turned sprites, the voices on each side, the buttons.
- `[atari_lynx]`: the card's pages, lines and memories, the arithmetic, the timers.
- `[atarilynx]`: cards (local), with the boot ROM and without.

## Sources

Gearlynx (GPL-3.0-or-later, Ignacio Sanchez). The boot ROM was read for what it leaves behind.
