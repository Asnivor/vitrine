<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
## Playing a Mega-CD disc

Choose a model with a CD drive and put the disc in. The console shows its own screen first: press Start there.

The disc and the console have to come from the same region. An American disc needs a Sega CD, a European one a European Mega-CD, and a Japanese one a Japanese model. If they differ, the console shows its music player with the disc's tracks and the game doesn't start.

Use a `.chd`, or a `.cue` with its files. An `.iso` alone leaves out the music tracks.

## The picture of a television

Many games draw see-through water and extra shades with fine stripes, which a television blended. Set **Signal** to **Composite** to see them that way. The waterfalls in *Sonic the Hedgehog* are the best-known case.

## Light guns

*T2: The Arcade Game*, *Body Count* and the Menacer's own six games take Sega's Menacer, and *Lethal Enforcers* takes Konami's Justifier. Vitrine plugs the right one into the second port when it knows the game; for any other, choose it under **Controller 2**. Aim with the mouse and shoot with its left button. Space is the gun's Start button, and the right and middle buttons are B and C. The games' own menus still want the gamepad or keyboard, and some let you choose between the gun and the pad there.

## Saved games

Mega-CD games share 8K of memory in the console, which Vitrine saves for you. If a game says that it is full, delete old entries in the console's own menu, or turn on "Backup RAM cartridge" in the machine's settings for another 128K. To use saves from another emulator, see [Saved games from other emulators](../guide/media.html#saved-games-from-other-emulators).

## 32X

A 32X game needs one of the three models with a 32X, of the same region as the game. The 32X also needs its three small boot ROMs in the firmware folder. Ordinary cartridges run on these models too.

Six games on CD want a Mega-CD and a 32X together, such as *Corpse Killer* and *Surgical Strike*. Choose the model with both. It needs the boot ROM of the second Mega-CD besides the three of the 32X, and plays ordinary Mega-CD and 32X games as well.

## LaserActive

Pioneer's LaserActive opens on its own player screen, from which you start a disc. It plays CDs, cartridges and the Mega LD games on LaserDisc.

A LaserDisc is an `.mmi` file of around 30 GB for each side. Vitrine reads it while the game plays, so keep it on a fast drive. When the game asks for the other side, press Backspace ("Disc Side").

American games need the American model and Japanese ones the Japanese model. LD-ROM² games are for NEC's module: choose one of the LaserActives of the PC Engine for them.
