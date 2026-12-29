<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# LaserDisc

LaserDiscs, and the player for them in Pioneer's LaserActive of 1993. Nothing in here knows which console is in the player's
slot: Sega's module uses it (`src/cores/megadrive/mega_cd.cpp`), and so does NEC's (`src/cores/pcengine/cd_unit.cpp`).

| File | What |
|---|---|
| `laser_disc.h` | `LaserDisc`: an `.mmi` image, a zip that isn't packed, with `MediaInfo.json` and the streams of each side. `LaserSide`: a side's pictures, analogue sound and digital tracks, all by the same time |
| `qoi2.h` | The packing of the pictures |
| `laser_player.h` | `LaserPlayer`: Pioneer's PD6103A as a module sees it, 32 registers in and 32 out |
| `disc_head.h` | `DiscHead`: what the player needs of the drive in the module, which reads the digital tracks |
| `laser_picture.h` | The disc's picture behind a console's |

## The image

An image has 30 GB for a side, so it is read as it plays: a picture and a sector of sound at a time. A picture is a whole frame of
910 by 525 dots with the blanked lines, its first field first. In the sound and the digital tracks time goes by a CD's sectors; a
second has 30/1.001 pictures. A side with constant angular velocity (CAV) numbers its pictures, one with constant linear velocity
(CLV) has the time only.

Lines 16 and 17 of a field carry a code of 24 bits (IEC 60857). One of them, 82CFFFh, tells the player to stand still.

## The player

What the registers do was measured on a LaserActive by ares's authors: trays and motor, seeking by track, time and
picture, a point to stop at, playing by steps, fast and backwards, a field held in memory, the faders, and the
mixing of the two sounds. Seeks take the time that they measured up to 1000 pictures, and go on from there by the same rule.

Not done:

- Bit 0 of input 19h, by which black is seen through.
- The console's picture rolls when it isn't locked to the disc's.
- What is held in memory is lost when the disc is turned.
- How long the trays and the motor take wasn't measured: a second here.
- Discs in PAL.

## Where it comes from

Ported from ares @ 620acad1fa (`ares/md/mcd/megald.cpp`, `cdd.cpp`, `nall/nall/decode/mmi.hpp`; ISC) and from the `qon` that it
carries (`thirdparty/qon`; MIT, Roger Sanders, after QOI by Dominic Szablewski). The zip's directory is read by code of our own,
as an image is larger than 4 GB.

Tests: `tests/laser_disc_tests.cpp`, with a small disc of our own (`tests/roms/megadrive/laserdisc.py`); the player's are in
`src/cores/megadrive/tests/laser_player_tests.cpp`.
