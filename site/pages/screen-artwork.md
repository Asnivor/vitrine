<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Screen artwork

Many LCD games had a scene printed behind the glass, and the Vectrex came with a coloured plastic sheet for each game. This artwork belongs to the makers, so Vitrine doesn't include it. If you have a copy, Vitrine shows it.

The page for each machine lists the games that can have artwork and the file name to use.

## Adding files

Put them into the `screen-artwork` folder in `userdata`, next to the `firmware` folder. Make the folder if it isn't there. Folders inside it are fine too. A file is either:

- a zip file made for MAME, such as `gnw_ball.zip` or `vectrex.zip`. Leave it zipped.
- a single PNG picture, which is stretched to fit the screen.

Start the machine again after adding a file.

## File names

Name the file as MAME does, or after the game. `Ball.zip`, `Game & Watch - Ball.png` and the model number `AC-01.png` all work for *Ball*. It doesn't matter which version of the artwork it is or who made it.

For the Vectrex, Vitrine reads the title from the cartridge, so the name of your game file doesn't matter. If you have a picture for a game that isn't in the list, give it the same name as the game file.

If a name could mean two games, such as `Fire.zip`, Vitrine uses it for neither until you say which.

## Checking what was found

Select the machine on the start screen and press **Firmware**. The artwork is listed below the ROMs, with the file each game has. **Choose…** picks a file for one game, whatever it is called, and **Reset** forgets your choice.

## Turning it off

Use the setting **Printed background** for LCD games, or **Colour overlay** for the Vectrex. Neither affects the game, and recordings play back the same with or without the artwork.
