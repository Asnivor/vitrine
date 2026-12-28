<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Nintendo's Game & Watch (`gamewatch`)

The pocket games with a liquid crystal display that Nintendo made from 1980 to 1991, with the Micro Vs. System and the Bassmate
Computer, which Nintendo built for Telko. One core, a model for each game: inside, they are one processor of Sharp's, some
buttons, a buzzer and the glass.

## 1. Models

| Model | Game | Year | Chip | Displays |
|---|---|---|---|---|
| `ball` | Ball | 1980 | SM5A | one |
| `flagman` | Flagman | 1980 | SM5A | one |
| `vermin` | Vermin | 1980 | SM5A | one |
| `fires` | Fire (Silver) | 1980 | SM5A | one |
| `judge` | Judge | 1980 | SM5A | one |
| `manholeg` | Manhole (Gold) | 1981 | SM5A | one |
| `helmet` | Helmet | 1981 | SM5A | one |
| `lion` | Lion | 1981 | SM5A | one |
| `pchute` | Parachute | 1981 | SM5A | one |
| `octopus` | Octopus | 1981 | SM5A | one |
| `popeye` | Popeye (Wide Screen) | 1981 | SM5A | one |
| `chef` | Chef | 1981 | SM5A | one |
| `mmouse` | Mickey Mouse (Wide Screen) | 1981 | SM5A | one |
| `egg` | Egg | 1981 | SM5A | one |
| `fire` | Fire (Wide Screen) | 1981 | SM5A | one |
| `tbridge` | Turtle Bridge | 1982 | SM510 | one |
| `fireatk` | Fire Attack | 1982 | SM510 | one |
| `stennis` | Snoopy Tennis | 1982 | SM510 | one |
| `opanic` | Oil Panic | 1982 | SM510 | two |
| `dkong` | Donkey Kong | 1982 | SM510 | two |
| `mickdon` | Mickey & Donald | 1982 | SM510 | two |
| `ghouse` | Green House | 1982 | SM510 | two |
| `dkong2` | Donkey Kong II | 1983 | SM510 | two |
| `mario` | Mario Bros. | 1983 | SM510 | two |
| `rshower` | Rain Shower | 1983 | SM510 | two |
| `lboat` | Life Boat | 1983 | SM510 | two |
| `pinball` | Pinball | 1983 | SM511 | two |
| `bjack` | Black Jack | 1985 | SM512 | two |
| `squish` | Squish | 1986 | SM510 | two |
| `bsweep` | Bomb Sweeper | 1987 | SM512 | two |
| `sbuster` | Safe Buster | 1988 | SM511 | two |
| `gcliff` | Gold Cliff | 1988 | SM512 | two |
| `zelda` | Zelda | 1989 | SM512 | two |
| `dkjr` | Donkey Kong Jr. (New Wide Screen) | 1982 | SM510 | one |
| `mariocm` | Mario's Cement Factory (New Wide Screen) | 1983 | SM510 | one |
| `manhole` | Manhole (New Wide Screen) | 1983 | SM510 | one |
| `tfish` | Tropical Fish | 1985 | SM510 | one |
| `smb` | Super Mario Bros. (Crystal Screen) | 1986 | SM511 | one |
| `smbn` | Super Mario Bros. (New Wide Screen) | 1988 | SM511 | one |
| `climber` | Climber (Crystal Screen) | 1986 | SM511 | one |
| `climbern` | Climber (New Wide Screen) | 1988 | SM511 | one |
| `bfight` | Balloon Fight (Crystal Screen) | 1986 | SM511 | one |
| `bfightn` | Balloon Fight (New Wide Screen) | 1988 | SM511 | one |
| `mariotj` | Mario the Juggler | 1991 | SM511 | one |
| `snoopyp` | Snoopy (Panorama Screen) | 1983 | SM511 | one |
| `popeyep` | Popeye (Panorama Screen) | 1983 | SM511 | one |
| `dkjrp` | Donkey Kong Jr. (Panorama Screen) | 1983 | SM511 | one |
| `mbaway` | Mario's Bombs Away | 1983 | SM511 | one |
| `mmousep` | Mickey Mouse (Panorama Screen) | 1984 | SM511 | one |
| `dkcirc` | Donkey Kong Circus | 1984 | SM511 | one |
| `ssparky` | Spitball Sparky | 1984 | SM510 | one |
| `cgrab` | Crab Grab | 1984 | SM510 | one |
| `boxing` | Micro Vs. System: Boxing | 1984 | SM511 | one |
| `dkong3` | Micro Vs. System: Donkey Kong 3 | 1984 | SM511 | one |
| `dkhockey` | Micro Vs. System: Donkey Kong Hockey | 1984 | SM511 | one |
| `bassmate` | Bassmate Computer | 1984 | SM511 | two |

A game needs its program, the melody of an SM511 or SM512, and a drawing of its glass, which is an SVG file. Those are the files of
MAME's sets, by the same names. None of them ships.

## 2. How it is emulated

- **The processor** ([`src/devices/cpu/sm510`](../src/devices/cpu/sm510/README.md)) runs whole instructions from the crystal of
  32768 Hz. A game halts it for most of the time; a button or the second's end wakes it.
- **The glass** ([`src/devices/video/lcd_glass`](../src/devices/video/lcd_glass/README.md)): each figure is a segment that the chip
  drives or not. The program's segments are looked at 1024 times a second, and a figure takes 83 milliseconds to turn dark or
  clear, which is our estimate for the liquid. That hides what the programs do between two pictures.
- **The sound** is one line to a buzzer: the program's own with an SM5A, 4096 Hz cut by the program with an SM510, and a melody
  generator with its own ROM in the later two.
- **A frame** is 1/60 s. The games have none; it is how often buttons are sampled.
- **Reset** presses the button in the hole marked ACL. **Power** takes the battery out and puts it back. After either the game shows
  every figure, or the clock at 12:00, until a button is pressed.
- **The debugger** shows addresses in the order that a page runs in, as the program counter is a shift register.
- The factory's test contacts, which give lives without end, aren't there.

## 3. Controls

| Buttons | Keys | Gamepad |
|---|---|---|
| Left, Right, Up, Down, and the button | arrows, Space | the cross or the left stick, A |
| Two buttons at each side (Flagman, Manhole, Lion, Egg, Mario Bros. and others) | Q A left, P L right | the cross up and down; Y and A, or the right stick |
| Judge | Q hit, A dodge; P and L for the second player | A and B on each gamepad |
| Micro Vs. System, second player | F H T G, R | the second gamepad |
| Black Jack | D Double Down, H Hit, S Stand, Return Enter | X, A, B, Y |
| Game A, or Game | 1 | Start |
| Game B, or Continue | 2 | Back |
| Time | 3 | RB |
| Alarm | 4 | LB |

To set the clock, press Reset, hold Time as the game's manual says, and use the game's buttons. The Alarm button on many games is
in a hole too.

## 4. Settings

`model` (sync); `volume` and `ghost`, how much of the unlit figures can be seen (cosmetic).

## 5. Checked

- `[sm510]`: the processor against Sharp's data sheets. `[lcdglass]`: the reader of drawings and the glass.
- `[gamewatch]`: games of each chip with their own programs start, play, beep and go back to a state.
- `tests/roms/gamewatch`: programs and drawings of ours for each chip, with one display and two.

## 6. Open

- **The printed scenery** behind the glass, and the coloured strips on it, aren't in the drawings, so the figures stand on plain
  grey. They would have to be drawn by us, for each game.
- The melody and speed of an instruction in the SM511 and SM512 are as MAME worked them out from the games, not from a manual.
- The time that the liquid takes, which a slow film of a game would settle.
- Eighteen of the games haven't been tried, as their files aren't here: Rain Shower, Life Boat, Pinball, Black Jack, Bomb Sweeper,
  the New Wide Screen Super Mario Bros., Climber and Balloon Fight, Mario the Juggler, the Panorama Screen Snoopy, Popeye and Mickey Mouse,
  Mario's Bombs Away, Donkey Kong Circus, Spitball Sparky, Crab Grab, Donkey Kong 3 and the Bassmate Computer.
- The other makers' games on the same chips (Konami, Tiger, Elektronika, Tronica) are to come as a core of their own.
