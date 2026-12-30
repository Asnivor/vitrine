<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Entex's Adventure Vision (`advision`)

A tabletop console from 1982, the first with a turning mirror for its picture. One model.

## 1. The machine

- An Intel 8048 at 11 MHz with 1K of ROM, 64 bytes of RAM and 1K more outside. The cartridge has 4K. Its first kilobyte is hidden
  behind the 8048's own ROM, unless the program raises P12.
- A column of forty red lights stands beside a mirror with two sides, which turns about seven times a second. The program waits for
  the pulse of each half turn and then gives the lights a new column every 60 microseconds, 150 of them. The motor has a speed of
  its own that the program can't change.
- What the program reads from the outer RAM also goes to one of five latches of eight lights, which P25 to P27 choose. P24 puts them
  all on the lights. Choosing none turns the lights off about 39 microseconds later.
- A COP411L makes the sound. It reads an order on four lines, and has a loudspeaker with two levels of loudness.

## 2. Firmware and cartridges

`advision.bios` (the 8048's ROM) and `advision.sound` (the COP411L's) are both needed. Entex sold four cartridges: Defender,
Turtles, Super Cobra and Space Force. Code Red is a demonstration from 2013, and draws columns of another width.

## 3. The picture

- The picture has 480 steps of 20 microseconds across, three to a column of the games, and four lines to each light, of which the
  first is dark. It is what the mirror shows in one half turn.
- A frame lasts a quarter of a half turn, so that the controls are read 56 times a second. A new picture comes every fourth frame.
  The flicker of the real one isn't shown.
- Two thin gaps stand at a third and two thirds of the picture: the console's own program is late there.

## 4. Controls

`P1 Up`, `Down`, `Left` and `Right` are the stick, and `P1 Button 1` to `4` the buttons. The console has them on both sides of the
stick, for either hand, and the two sets are wired to each other. "Reset" switches the console off and on.

## 5. Checked

`tests/roms/advision` has programs of ours for both processors and a cartridge, which fill the picture with a pattern, show the
controls in it and sound every order. `[advision]` tests the mirror by itself, and the real cartridges, which are local.

## 6. Notes

- The expansion port, which nothing ever used.

## Open items

In the issue tracker, under [`core: advision`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+advision%22).
