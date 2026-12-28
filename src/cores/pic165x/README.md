<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Electronic games on General Instrument's PIC

Atari's Touch Me, Ideal's Maniac and Flash, Match Me, Melody Madness, Le Boom, the Sound FX Phasor, Rocket Pinball and
others. What it does, how it was checked and what is open is in [`docs/pic165x.md`](../../../docs/pic165x.md).

| File | Contents |
|---|---|
| `pic165x.h/.cpp` | The machine around the processor, and the factory |
| `volume.h` | The capacitors that let some of the games' sounds fade |
| `games.h` | What a game's table says: its chip, what its pins drive and what they read |
| `games/` | The tables, with the lights, the buttons and the case |
| `tests/` | `[pic165x]` with the games' own programs, which are local |

The processor is `src/devices/cpu/pic165x/`, and what every game with lights has in common is `src/cores/handhelds/`.
