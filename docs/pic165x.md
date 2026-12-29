<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Electronic games on General Instrument's PIC (`pic165x`)

Electronic games of 1979 to 1981 on the PIC1650 and PIC1655, 8-bit processors with 512 words of program.

## 1. Status

| Model | Game | Chip | Clock |
|---|---|---|---|
| `touchme` | Touch Me (Atari, 1979) | PIC1655A | 250 kHz |
| `maniac` | Maniac (Ideal, 1979) | PIC1655A | 1000 kHz |
| `flash` | Flash (Ideal, 1980) | PIC1655A | 1050 kHz |
| `matchme` | Match Me (Kingsford, 1980) | PIC1655A | 1200 or 1300 kHz, by its Speed switch |
| `melodym` | Melody Madness (GAF, 1980) | PIC1655A | 1000 kHz |
| `leboom` | Le Boom (Lakeside, 1980) | PIC1655A | 1000 kHz |
| `sfxphasor` | Sound FX Phasor (Electroplay, 1981) | PIC1655A | 950 kHz |
| `rockpin` | Rocket Pinball (Tiger Electronics, 1979) | PIC1650A | 450 kHz |
| `hccbaskb` | Half Court Computer Basketball (Tiger Electronics, 1979) | PIC1655A | 800 kHz |
| `drdunk` | Dr. Dunk (Kmart, 1979) | PIC1655A | 800 kHz |
| `ttfball` | Football (1655A-033) (Toytronic, 1979) | PIC1655A | 550 kHz |
| `ttfballa` | Football (1655-024) (Toytronic, 1979) | PIC1655 | 500 kHz |
| `us2pfball` | Electronic 2-Player Football (U.S. Games, 1981) | PIC1650A | 800 kHz |

The clocks are MAME's estimates, from the resistor and capacitor on each board. Four of them make a cycle.

Everything about the picture, the frame, the switches and the debugger is as in [tms1000.md](tms1000.md). The processor is
[`src/devices/cpu/pic165x`](../src/devices/cpu/pic165x/README.md). Addresses in the debugger are those of words.

- **Touch Me** is the pocket version of Atari's arcade game of 1974, which Ralph Baer turned into Simon.
- **Maniac**, by Ralph Baer, has four contests for two to four players: press when the music stops, count its notes, know a
  pattern again, and guess how long a note was.
- **Flash** hung on a wall, and its players threw bean bags at the targets. Two buttons at a time, or many in a row, can lock it up,
  as the manual warns.
- **Match Me** was also sold as Me Too, Gotcha!, Encore and Follow Me. Its Speed switch adds a capacitor to the clock.
- **Le Boom** ticks until the player finds how to stop it. The columns are, from the left, the game, the rows of buttons in
  play and the length of the fuse, which start it, and then the twelve buttons of the bomb.
- **Sound FX Phasor** has no lights. On / Sounds makes the noises that its keys name, and On / Music plays notes; F starts a
  change to the sound: A and B its vibrato, C how it fades, D to F its timbre. It switches itself off, and either button brings it back.
- **Flash, Le Boom and the Phasor** fade: a pin fills a capacitor, which then runs down. The first two follow MAME's times. The
  Phasor's is worked out from the parts on its board.
- **Toytronic's Football** came twice. The second has a joystick and lets a tone from the board through; its pitch (3,500 Hz) is
  MAME's guess.

## 2. Controls

| Game | Keys | Gamepad |
|---|---|---|
| Touch Me | arrows or 1 to 4 the colours, Return Start, L Last, H High, G Skill, M game | the cross or X, Y, A, B; Start, LB, RB, LT, Back |
| Maniac | 1 or Space, 2, 3, 4 the players | A on four gamepads |
| Flash | 1 to 8 the targets, from the top clockwise; before a game 6 chooses the game, 4 the players, and 5 or Return starts | the cross and buttons |
| Match Me | 1 to 8, Return Start, L Last, O Long; U music, S speed, G skill, M game | the cross and buttons, Start, LB |
| Melody Madness | five rows of keys from 1 to 5 down to N to / as on the case; 7 to 0 the modes | most of the notes; Start Novice |
| Le Boom | six columns of keys from 1 Q A Z to 6 Y H N, as on the case | the cross, the shoulders, both sticks and the buttons |
| Sound FX Phasor | 0 to 9 and A to F, F1 and F2 switch it on | as the other keypads; Start and Back |
| Rocket Pinball | Left and Right or Z and / the flippers, Space the ball | LB and RB, A |
| The sports | arrows, Space Shoot or Kick, S Status, C Score, F Forward | the cross, A, Back, Start |
| 2-Player Football | arrows and W A S D the players, Space Kick or Pass, C Status, B run or pass, 3 Players | the crosses of two gamepads, A, Start, X, LB |
| Switches | G Skill level | LT |

## 3. Checked

`[pic165x]`: the processor, and the games with their programs. `tests/roms/pic165x`: a program of ours in each game's place.

## 4. Open

- Not here: Caprice's Pro-Action Baseball and U.S. Games' Programmable Baseball. Their programs are dumped, but nobody has written
  down where their 36 lights lie on the field. Ramtex' Space Invaders and VTech's Soccer 2 aren't dumped.
- The order and colours of Match Me's lights follow its case; the brightness of a ball carrier on the sports fields is the display's
  own, by how long the chip lights it.
