<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Electronic games on NEC's uCOM-4 (`ucom4`)

Games of around 1980 with lamps, LEDs or a display of simple shapes on one of NEC's four-bit processors. Those whose display is a
drawing (Astro Wars, Caveman) are in [vfdgames.md](vfdgames.md).

## 1. Status

| Model | Game | Chip | Clock |
|---|---|---|---|
| `grobot9` | Game Robot 9 (Takatoku Toys, 1980), in America Mego's Fabulous Fred | uPD557L | 160 kHz |
| `tactix` | Tactix (Castle Toy, 1980) | uPD557L | 200 kHz |
| `ctntune` | Name That Tune (Castle Toy, 1980) | uPD557L | 200 kHz |
| `mvbfree` | Mini-Vid: Break Free (Mego, 1979) | uPD553 | 400 kHz |
| `efball` | Electronic Football (Epoch, 1980) | uPD553 | 400 kHz |

Football has a ceramic resonator. The other clocks are MAME's estimates.

Everything about the picture, the frame, the switches and the debugger is as in [tms1000.md](tms1000.md). The processor is
[`src/devices/cpu/ucom4`](../src/devices/cpu/ucom4/README.md).

Name That Tune switches itself off when nobody plays, and Start brings it back. Its display has one digit and two noughts that
light up with the supply: a bid of 3 shows as 300 dollars.

## 2. Controls

| Game | Keys | Gamepad |
|---|---|---|
| Game Robot 9 | 1 to 9 as numbered on the case, or the keypad as they lie on it; Return Start/Pitch, S Select, Space Hit, R Repeat, T Rest, Y Eighth Note | LB, Up, RB, Left, A, Right, LT, Down, RT as they lie; Start, LStick, B, Back, X, Y |
| Tactix | 1 2 3 4, Q W E R, A S D F, Z X C V: the case's rows; T Computer's Turn, Return New Game | the buttons, the cross, the sticks; Back, Start |
| Name That Tune | 1 to 9 and 0 the bid, Y and R the big buttons, Space Play, Return Start | the cross, shoulders and right stick; Y, B, A, Start |
| Break Free | Up and Down; player 2 W and S; 1 the game | the cross, on two gamepads; Back |
| Electronic Football | Up, Down, Right, Space Pass, K Kick, Return Down/Field, Tab Score/Time; player 2 W, S and Q; 2 skill, 3 players | the cross, A, B, Start, Back; LT, LB |

## 3. Checked

`[ucom4]`: the processor, and the games with their programs. `tests/roms/ucom4`: a program of ours in each game's place.

## 4. Open items

In the issue tracker, under [`core: ucom4`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+ucom4%22).
