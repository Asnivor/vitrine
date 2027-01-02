<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Entex's Select-A-Game Machine (`selectagame`)

A tabletop console with cartridges, from 1981. One model, no firmware.

## 1. The machine

- Two players sit at either end, the visitors and the home side, with seven buttons each. Between them is a fluorescent display:
  a field of 7 columns and 8 rows, where each place has a blue-green lamp and an orange one, and six digits beside it.
- The console has no processor. Five of its six cartridges have a Hitachi HD38800, which runs at 450 kHz from the console's
  circuit. Football 4 has a Texas Instruments TMS1670 with an oscillator of its own, at about 375 kHz.
- The program lights the grids in turns, and six of them ask for the buttons at the same time. The loudspeaker is on one line.
- Three switches choose the players (a demonstration, one or two), the skill level and the game.

## 2. Cartridges

| Cartridge | Processor |
|---|---|
| Baseball 4, Basketball 3, Pac-Man 2, Pinball, Space Invader 2 | HD38800 |
| Football 4 | TMS1670 |

These six are all that Entex sold; Battleship and Turtles were announced.

- An HD38800's file has 4352 bytes: the program and 256 bytes of patterns. One of 8192 bytes, with the patterns at `$1E80`, is
  taken as well.
- A TMS1670's program has 4096 bytes and doesn't run without its output array, a file of 557 bytes. Insert the zip that has both,
  as MAME's software list does, or one file with the array after the program.

## 3. Controls

- `P1 Button 1` to `7` are the visitors', at the bottom of the picture, and `P2 Button 1` to `7` the home side's. 1 to 4 point up,
  right, down and left as their player sees it. What each does is printed on the cartridge's overlay.
- "Seen from" turns the machine round for the player at the home side, lettering upright. Automatic does so for Space Invader 2, whose
  invaders come down towards that side and whose ship the home side's buttons steer.
- `Players Switch`, `Skill Switch` and `Game Switch` move on by one position.
- "Reset" switches the console off and on, which starts a new game.

## 4. Checked

`tests/roms/selectagame` has a program for each processor that lights every grid, shows every button and switch and sounds the
loudspeaker. `[selectagame]` runs the real cartridges, which are local.

## 5. Open items

In the issue tracker, under [`core: selectagame`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+selectagame%22).
