<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# SNK Neo Geo (`neogeo`)

SNK's console of 1990, the Advanced Entertainment System, which has the hardware of its arcade boards: a 68000, a Z80 for the sound, a YM2610 and a
video chip that makes everything of sprites.

## The models

| Model | Console's ROM | What sets it apart |
|---|---|---|
| Neo Geo (America and Europe) | `neo-epo.bin` | games are in English, and some have less blood |
| Neo Geo (Japan) | `neo-po.bin` | games are in Japanese |

Both have the American and Japanese picture of 264 lines at 59.19 Hz. The console's ROM is needed. "Console's ROM" can be set to the Universe BIOS
instead, which has a menu with the region, the arcade's rules and cheats.

## The machine

- Everything counts the 68000's 12 MHz. An access to the cartridge's program costs it one cycle more, one to the memory card two. The 68000 is Moira.
- 000000 is the cartridge's first megabyte, 100000 64K of RAM, 200000 the cartridge's second megabyte or what its board makes of it, 300000 to
  380000 the controllers and the switches, 3C0000 the video chip, 400000 the colours in two banks, 800000 the memory card, C00000 the console's ROM.
- The Z80 has 2K of RAM and four windows on its program, which reading a port moves. The 68000's command gives it a non-maskable interrupt.
- Video chip: [`devices/video/snk_lspc`](../src/devices/video/snk_lspc/README.md). Sound chip:
  [`devices/sound/ym2610`](../src/devices/sound/ym2610/README.md).

## Cartridges

Two kinds of file:

- **`.neo`**: one file with all the ROMs, already in the clear.
- **A set of ROMs in a zip**, as MAME has them. The slot makes a `.neo` of it. A game whose set is only a part of another's needs the files of both in
  one zip.

Later cartridges are enciphered; which one is told by the CRC-32 of a ROM, and the slot deciphers the graphics (CMC42, CMC50), the characters in them, the
program (SMA, PVC, kof98 and the 2002 boards) and the sound (CMC50's program, PCM2's samples).

The boards: a second bank of up to 8M; the link cartridge's port without a link; BrezzaSoft's RAM, which a battery keeps; the PRO-CT0 of Fatal Fury 2; the
covered words of King of Fighters '98; the questions of Metal Slug X; the SMA's banks and random numbers in six arrangements; the PVC's colours and
banks.

## Controllers

- **Joysticks** with A to D, Start and Select. On the keyboard A and B are Z and X, C and D are A and S.
- **The Mahjong controller** with 21 buttons, by itself for the games that were made for it, or by the setting.
- **Borders**: games draw in all 320 dots of a line or leave 8 black at each side. `look_at_sides` in `neogeo.cpp` tells them apart, without the
  lowest 8 lines, which *Metal Slug* and *Turf Masters* leave uncovered, and the picture is shown without the strips (`VideoView::used`).
- **The memory card** of 2K is in its slot unless it is taken out in the settings. It is saved for each cartridge, together with a board's battery.
  A file in its slot is a card for any number of games.

## Notes

- The arcade's boards (MVS) and the Neo Geo CD, which is an entry of its own.

## Open items

In the issue tracker, under [`core: neogeo`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+neogeo%22).

## Checked

- `tests/roms/neogeo`: a cartridge of our own with a stand-in for the console's ROM: the memories, the card, both interrupts, the Z80 with its windows and
  timer, the controllers' lines, sprites turned, shrunk, joined and moving, a change of colour in the middle of the picture, all the voices.
- `[neogeo]`: files and sets, the boards by themselves; cartridges with the real ROMs in both models (local). `[snk_lspc]` and `[ym2610]`: the chips.
- The rules for sets were compared with all 307 of MAME's list.

## Sources

- MAME's `src/mame/snk/`, `src/devices/bus/neogeo/` (BSD-3-Clause) and `hash/neogeo.xml` (CC0).
- Geolith (BSD-3-Clause).
- The Neo Geo Development Wiki, for the chips' timing.
