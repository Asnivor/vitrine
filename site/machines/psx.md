<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
## What you need

A disc image, and the BIOS of the console you choose, which Vitrine can't include. Put the BIOS file in the firmware folder.

## Which model

A PlayStation only plays discs made for its own part of the world. Choose a model ending in 1 for American discs, 2 for European ones (they run at 50 Hz)
and 0 for Japanese ones. When you start a game from the list, Vitrine reads the region from the disc and picks the model.

## Starting a game

Insert the disc and the console starts it after its logo. A disc can be a CHD file, an ISO, or a cue sheet with its files beside it. With a music CD, or
no disc, you get the console's CD player and memory card manager.

## European games that need an extra file

About a hundred European games check data that most disc images leave out (the protection is called LibCrypt). Without it they start, and go wrong later:
the game may hang, or a level can't be finished. Vitrine tells you when a game asks for the data and it isn't there. Put the disc's `.sbi` or `.lsd` file
in the same folder as the image, with the same name, or anywhere in the firmware folder, and insert the disc again. In the firmware folder the file can
have the image's name or the serial number that is printed on the disc: `SLES-02965.sbi`. A `.chd` that holds the data itself needs no file.

## Modchips

In the machine's settings you can fit a modchip. It lets the console start homebrew, discs from other regions and copies without Sony's licence mark. Use
"Stealth": some later games refuse to run when they find the older, permanent kind.

## Controls

The first pad is a DualShock, on the keyboard and on the first gamepad. If your gamepad has motors, it vibrates when the game asks for it. Some games of 1997
and 1998 use the sticks only after you press the pad's `Analog` button: push both sticks of your gamepad in, or press Tab. While Analog is off, the left stick does the
same as the four direction buttons. The console's own menu, which you see without a disc, only works with Analog off.

In the machine's settings you can plug in something else: the plain digital pad, a mouse, a light gun, a neGcon, a dance mat, or a multitap for more pads.

## Saved games

Games save to the memory cards. Each console has two of its own, and Vitrine keeps them for you.

You can use your cards from other emulators too. Open the **Media** menu and insert the file in one of the card slots. Vitrine takes whole cards
(`.mcr`, `.mcd`, `.srm`, `.gme`, `.mem`, `.vgs`, `.vmp`) and single saves (`.mcs`, `.psx`, `.psv`). Your file stays as it is, and Vitrine keeps what the game
saves. To have it written into the file as well, turn on **Write changed disks back to their files** in **Settings > Vitrine**.

**New card** makes an empty card in `userdata/cards` and puts it in. What you save goes straight into that file. **Save a copy** writes the card that is in
the slot to the same folder, to use in another emulator. The [media tool](../guide/media-tool.html) opens all of these files: it lists the saves with their
titles and icons, copies them from card to card, and converts between the formats.

## Picture

Borders is on Crop from the start. The console leaves a black strip at each side of its picture, which the frame of a television mostly hid, so
Vitrine leaves the strips out. With a bezel round the picture, a few lines at the top and bottom are hidden too, as they were on a television, so that the
picture fills the screen. Turn the bezel off, or choose Show, if a game writes close to the edge.

## Speed

The Recompiler setting is on from the start. It runs the console's programs faster and plays exactly the same. Turn it off only to find out whether a
fault comes from it.
