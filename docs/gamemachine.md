<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# VTech Game Machine (`gamemachine`)

One Mostek MK3870 with four games and a calculator in its 2K of ROM, a display of twelve digits, and twenty keys.

| Model | Machine | Games |
|---|---|---|
| `gamemach` | The Game Machine, a table-top console of 1978: Waddingtons 2001, Cheryco Bingo 2000, later VTech's own Computer Game System | 1 Shooting Gallery, 2 Black Jack, 3 Code Hunter, 4 Grand Prix, 0 calculator |
| `v4in1eg` | 4 in 1 Electronic Games, hand-held, 1979: also Radio Shack's Electronic Games, Grandstand's 4-in-1 | Speedway, Brain Drain, Black Jack, calculator |

Game Machine 2 (five games) and the hand-held Mini Game Machine with a fluorescent display aren't dumped.

## Playing

The table-top one beeps its games' numbers when it is switched on, then waits for one. Return leaves a game.
In Grand Prix 1 is the gas, 0 the brake, and the three keys at the right of the upper and of the lower row steer up and
down. In Shooting Gallery the keys stand for the digits above them.

## How it works

- Ports 0 and 1 choose digits, port 5 gives the segments, and the same lines ask two rows of keys, which answer on port 1. The
  brightness of the digits is what the program's scanning gives them.
- The hand-held one's loudspeaker is a bit of port 4, and four more bits are its lamps.
- The table-top one's port 4 works a 555 timer: five bits connect capacitors, one holds it still, and two move its control
  voltage, at once or, with 470 uF connected, in a slide of about a second. `voice.h` works the circuit out; the notes and
  slides come from it and not from a table.
- **Speed**: not certain. The chip's clock is an RC oscillator. The hand-held one runs at the 4.4 MHz that Sean Riddle
  measured, the table-top one at MAME's 4.2 MHz, which videos of it suggest.

## Notes

- MAME notes digits that stay lit after a crash in Grand Prix. That is the program's.

## Open items

In the issue tracker, under [`core: gamemachine`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+gamemachine%22).

## Checked

- `tests/roms/gamemachine`: our own program in both (`[testrom]`).
- `[gamemachine]`: the sound circuit's pitches and slide; with the real programs (local) the start and the games.
- `[mk3870]`: the chip's timer.
