<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
## Which console

Pick the console from the same part of the world as your cartridge. Many games refuse to start on another one, and Vitrine tells you when they don't match.

## Cartridges with chips

Some cartridges have a chip whose own program isn't in the usual files. Super Mario Kart and Pilotwings need `dsp1b.bin`, Mega Man X2 and X3 need `cx4.bin`. The firmware page lists them all.

Far East of Eden Zero tests its cartridge the first time. Press A, choose Power when it says it is done, press B, and choose Power once more. After that it starts as usual.

## Small cartridges

Some games have been changed by fans to play CD-quality music through a chip called the MSU-1. Keep the files together: `Game.sfc`, `Game.msu` and `Game-1.pcm`, `Game-2.pcm` and so on, all with the same name, or put them all in one zip. Then open the `.sfc` or the zip as usual.

Small cartridges for the Sufami Turbo (`.st`) and memory packs for the Satellaview (`.bs`) have slots of their own. The adapter goes in by itself if you have `sufami.sfc` or `bsx.sfc`.

## Game Boy games

A Game Boy cartridge plays in the Super Game Boy, with its frames and colours. Put the `.gb` file into the slot for small cartridges. You need the Super Game Boy's own file, `sgb.sfc`. For the later Super Game Boy 2, choose it in the machine's settings; its file is `sgb2.sfc`.

Press L and R together for the Super Game Boy's menu.

## Mouse and light guns

A mouse in the first port is chosen for Mario Paint. For the Super Scope and the Justifier, set Controller 2 in the machine's settings, then aim with the mouse.

## Cards with barcodes

A few Japanese games read cards through a Barcode Battler II, for example Barcode Battler Senki. Set Controller 2 to "Barcode Battler II" in the machine's settings. When the game asks for a card, type the digits under its bars with the number keys and press Insert. Any barcode works, including the ones on food packets.
