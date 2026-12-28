<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Fluorescent tabletop games (`vfdgames`)

Tabletop and pocket games of 1979 to 1984 with a vacuum fluorescent display, on Hitachi's HMCS40, NEC's uCOM-4 and Mitsubishi's MELPS 4 processors. One
core, a model for each game. The processors are in `src/devices/cpu/hmcs40`, `ucom4` and `melps4`.

## 1. Models

| Model | Game | Maker | Year | Chip |
|---|---|---|---|---|
| `bambball` | Dribble Away Basketball | Bambino | 1979 | HMCS43 |
| `bmboxing` | Knock-Em Out Boxing | Bambino | 1979 | HMCS43 |
| `ufombs` | UFO Master-Blaster Station | Bambino | 1979 | uPD552 |
| `ssfball` | Super Star Football | Bambino | 1979 | uPD553 |
| `bmsoccer` | Kick The Goal Soccer | Bambino | 1979 | uPD552 |
| `splasfgt` | Space Laser Fight | Bambino | 1980 | uPD553 |
| `bmsafari` | Safari | Bambino | 1981 | uPD552 |
| `bmcfball` | Football Classic | Bambino | 1982 | uPD553 |
| `bgunf` | Gunfighter | Bandai | 1980 | uPD553 |
| `packmon` | Packri Monster | Bandai | 1981 | HMCS44 |
| `bgalaxn` | Galaxian | Bandai | 1981 | uPD553 |
| `bfriskyt` | Frisky Tom | Bandai | 1982 | HMCS44 |
| `bzaxxon` | Zaxxon | Bandai | 1982 | HMCS44 |
| `bcclimbr` | Crazy Climber | Bandai | 1982 | uPD553 |
| `zackman` | Zackman | Bandai | 1983 | HMCS45 |
| `bpengo` | Pengo | Bandai | 1983 | HMCS45 |
| `bbtime` | Burger Time | Bandai | 1983 | HMCS45 |
| `bdoramon` | Dokodemo Dorayaki Doraemon | Bandai | 1983 | HMCS44 |
| `bultrman` | Ultraman Monster Battle | Bandai | 1983 | HMCS44 |
| `machiman` | Machine Man | Bandai | 1984 | HMCS45 |
| `pairmtch` | Pair Match | Bandai | 1984 | two HMCS45 |
| `alnattck` | Alien Attack | Coleco | 1981 | HMCS44 |
| `cpacman` | Pac-Man | Coleco | 1981 | HMCS45 |
| `cdkong` | Donkey Kong | Coleco | 1982 | HMCS45 |
| `cgalaxn` | Galaxian | Coleco | 1982 | HMCS44 |
| `cfrogger` | Frogger | Coleco | 1982 | M58846 |
| `cmspacmn` | Ms. Pac-Man | Coleco | 1983 | HMCS45 |
| `egalaxn2` | Galaxian 2 | Entex | 1981 | HMCS45 |
| `epacman2` | Pac Man 2 | Entex | 1981 | HMCS45 |
| `epacman2r` | Pac Man 2, red Pac Man | Entex | 1981 | HMCS45 |
| `einvader2` | Super Space Invader 2 | Entex | 1982 | HMCS44 |
| `eturtles` | Turtles | Entex | 1982 | HMCS45, COP411L |
| `estargte` | Stargate | Entex | 1982 | HMCS45, COP411L |
| `einspace` | Invader From Space | Epoch | 1980 | uPD552 |
| `galaxy2` | Galaxy II | Epoch | 1981 | uPD553 |
| `galaxy2b` | Galaxy II, earlier display | Epoch | 1981 | uPD553 |
| `astrocmd` | Astro Command | Epoch | 1982 | uPD553 |
| `edracula` | Dracula | Epoch | 1982 | uPD553 |
| `ghalien` | Heiankyo Alien | Gakken | 1980 | HMCS44 |
| `gckong` | Crazy Kong | Gakken | 1982 | HMCS44 |
| `gscobra` | Super Cobra | Gakken | 1982 | HMCS45 |
| `gjungler` | Jungler | Gakken | 1982 | M58846 |
| `gdigdug` | Dig Dug | Gakken | 1983 | HMCS45 |
| `mwcbaseb` | World Championship Baseball | Mattel | 1980 | HMCS45 |
| `msthawk` | Star Hawk | Mattel | 1982 | HMCS44 |
| `pbqbert` | Q*Bert | Parker Brothers | 1983 | HMCS45 |
| `tccombat` | Cosmic Combat | Tomy | 1980 | uPD552 |
| `tmtennis` | Tennis | Tomy | 1980 | uPD552 |
| `tmtron` | Tron | Tomy | 1982 | HMCS44 |
| `kingman` | Kingman | Tomy | 1982 | HMCS44 |
| `tmpacman` | Pac Man | Tomy | 1982 | uPD553 |
| `tmscramb` | Scramble | Tomy | 1982 | uPD553 |
| `tcaveman` | Caveman | Tomy | 1982 | uPD553 |
| `alnchase` | Alien Chase | Tomy | 1984 | uPD553 |
| `vinvader` | Invaders | VTech | 1981 | HMCS43 |

Coleco's Pac-Man takes either of its two programs. Football Classic and the second Galaxy II are the same programs as another
model's with another display. Each game needs its program and the drawing of its display (`docs/firmware.md`).

## 2. The machine

- Every game is a processor with its program inside, a display, buttons, a loudspeaker on one or two pins, and slide switches.
  `hmcs40_games.cpp`, `ucom4_games.cpp` and `melps4_games.cpp` say which pin goes where, as text (`"R00-R33 D0-D3"`), and `pins.h` turns that into
  sixteen sums for each group of four pins, so that a change of an output costs one look for each group.
- **The display**: the program lights up one grid after the other, with the plates that belong to it. `VfdMeter` counts how long each
  crossing was on in a frame or the one before (Donkey Kong takes longer than a frame for its grids), and lets it go dark over a few. The figures come from the drawings, which have a title "grid.plate" for
  each, in the colours of the glass. What has the title "grid.a" lights up with its grid.
- **The keys** hang on lines that the program sets, or on the supply, and lead to a port, to D or to an interrupt. On the HMCS40
  many games have all their buttons on one interrupt pin and look which line was set.
- **The clocks** are those of MAME, most of them estimates from recordings. Sixty frames a second are ours: the machines have none.
- Donkey Kong's sound fades after its pin has gone low (MAME's estimate). In Tomy's Tennis the skill switch slows the processor
  down on Pro 1.
- Pair Match has a second HMCS45 that plays its tunes. The two run side by side, cycle for cycle, with a port each way and two pins on
  which they ask and answer. No drawing of its display is known: ours shows the thirty-two places for cards, the players' four digits and the
  two bars of dashes where MAME's description has them.
- Entex's Turtles and Stargate have a COP411 for their sounds. It runs beside the game's processor by its own clock, reads its orders on
  four lines, and answers with an interrupt.
- The slide switches are buttons here, `Skill Switch` and `Players Switch`, each press being the next position; a message says which.
  Reset is the power switch. Frogger's and Jungler's start button holds the processor in its reset.

## 3. Choosing a game

Some of Coleco's games are chosen by the button that is held first after the power comes on:

| Game | Left | Right | Up | Down | Player 2 |
|---|---|---|---|---|---|
| Galaxian | Galaxian | Midway's Attackers | | | left and right: head to head, short and long |
| Pac-Man | head to head | Pac-Man | Eat & Run | demonstration | |
| Ms. Pac-Man | Ms. Pac-Man | | demonstration | head to head | |

- Entex's games show their demonstration if the players' switch stands there and the button is held while the power comes on.
- Stargate shows its demonstration if Inviso is held while the power comes on.
- World Championship Baseball is for two; hold P1's 1 while the power comes on to play against the machine.
- Kick The Goal: press the display button twice. Alien Chase: press up. Super Star Football: press the kick button.

## 4. Tests

`tests/roms/vfdgames` has a program for each of the five sizes of chip that goes through all pins as grids or strobes, shows its
memory on the display, and tries the memory, sums, the patterns' instruction, the timer and the interrupts. `[vfdgames]` tries the
tables, the display's brightness and, with the local files, every game: it lights up, changes and beeps.

## 5. Open

- Galaxian's whine for a diving alien (Coleco) comes from parts beside the processor, which aren't modelled.
- MAME has no drawing of the displays of Wantame Game Man, Kiteyo Parman, Toukon Juohmaru, Go Go Dynaman, Gakken's Defender, Pucki & Monsters and Bombman.
- Gakken's own Frogger has another program than Coleco's, which nobody has read out.
- The knob of Entex's Turtles and Stargate that sets the speed isn't here; they run as in its middle.
- NEC's games with lamps (Tactix, Name That Tune, Fabulous Fred, Mini-Vid Break Free) are in [ucom4.md](ucom4.md). Still open is Mattel's Computer Gin.
