<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Milton Bradley's Microvision (`microvision`)

The first handheld console with cartridges, from November 1979. One model, no firmware.

## 1. The machine

- The console has a display of 16 by 16 dots with its driver (Hughes HLCD 0488), a membrane of 3 by 4 buttons, a knob and a
  piezo buzzer. It has no processor.
- Each cartridge brings the processor, with the program inside. The first ones had an Intel 8021 (1K) and wanted two
  batteries; later ones have a Texas Instruments TMS1100 (2K) at about 500 kHz.
- The driver takes four bits at a time, eight times for one row and its columns, and the program must keep doing so. Several
  rows can be on at once.
- A capacitor is charged through the knob, and the program counts how long that takes.
- A cartridge covers the buttons it doesn't use, so those never close. The table in `cartridges.cpp` knows which.

## 2. Cartridges

Files of 2K (TMS1100) or 1K (8021), with the extension `.bin`, `.rom` or `.mvc`. Milton Bradley's are recognised by SHA-1.

| Cartridge | Processor |
|---|---|
| Alien Raiders, Baseball, Block Buster, Bowling, Connect Four, Cosmic Hunter, Mindbuster, Phaser Strike, Pinball, Sea Duel, Super Blockbuster, Vegas Slots | TMS1100 |
| Connect Four, the early version | 8021 |
| Homemade: Tetris (both versions) and MicroBird | TMS1100 or 8021 |

For a cartridge that isn't known, its size tells the processor. Two settings then help: "TMS1100 outputs" for the order of the
data lines, a mask option of the chip, and "The cartridge reads the knob".

## 3. Controls

- The twelve buttons are `P1 Button 1` to `12`, from the top left, row by row. What each does is printed on the cartridge.
- The knob turns with `P1 Knob Left` and `Right`, or follows the pointer or a stick through the axis `P1 Knob X`.

## 4. Checked

`tests/roms/microvision` has a program for each processor that shows the buttons, the knob's time and a pattern, and sounds the
buzzer. `[microvision]` runs the real cartridges, which are local.

## 5. Open

- The 8021 versions of Block Buster and Bowling, and of others that may exist, aren't dumped.
- The knob's times and the liquid's speed are estimates. The knob's whole turn covers a little more than Block Buster's
  paddle needs from wall to wall.
- The coloured frame and the names of the buttons that each cartridge puts around the display aren't drawn.
