<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Mark III, Master System and Game Gear

| File | What |
|---|---|
| `sms.cpp` | the consoles: map, ports, sounds, the light gun and the 3-D glasses, the models, the settings |
| `cartridge.h/.cpp` | the cartridges' boards, and the table of games that need another board or controller |
| `gear.h/.cpp` | what only a Game Gear has: the socket for a cable, and the LCD |
| `controllers.h/.cpp` | a controller port, with a pad, Light Phaser, Paddle Control or Sports Pad |

The video chip is `devices/video/sega315_5124`. The boards and controllers come from MAME (BSD-3-Clause), see `THIRD-PARTY-NOTICES.md`. What it does,
how it was checked and what is open is in [`docs/sms.md`](../../../docs/sms.md). `tests/` has `[sms]`, with real cartridges, which are local.
