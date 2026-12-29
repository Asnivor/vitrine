<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Capcom CPS Changer (`cpschanger`)

Capcom's console of 1994, sold in the USA as the Power System: a box with a power supply, a video encoder and sockets for two Super Famicom
controllers. A game is a whole CPS-1 arcade board in a case like a cartridge's. So the core is a CPS-1 board, with what is in the game's file deciding
which. One model.

## The machine

- Time is in 120ths of a microsecond. The picture is 512 dots of 8 MHz by 262 lines, 59.64 Hz, of which 384 by 224 are shown.
- A 68000 (Moira) of 10 or 12 MHz, 64K, 192K for the picture. Its blank interrupt is level 2.
- Picture: [`devices/video/cps1`](../src/devices/video/cps1/README.md): the CPS-A, the CPS-B in 13 arrangements of its registers, and the PALs, which
  share the graphics out. Its DMA takes the bus from the 68000, which waits at its next access.
- The first boards' sound: a Z80 of 3.58 MHz with 2K, a YM2151 (mono) and an [`MSM6295`](../src/devices/sound/msm6295/README.md), which has a filter of
  its own. The two are mixed as jtcores measured it.
- The later boards' sound: a Kabuki of 8 MHz, that is a Z80 whose first 32K are scrambled, a [QSound chip](../src/devices/sound/qsound/README.md), 8K shared
  with the 68000, and a 93C46 with 128 bytes in place of the switches. Vitrine keeps the EEPROM's contents for each game.

## Games

Two kinds of file:

- **A set of ROMs in a zip**, as MAME has them, with all of a game's ROMs in the one archive: a set that is only a part of another's needs the files of both.
  The ROMs are told by their CRC-32, so their names don't matter. When an archive has several versions, the one for the CPS Changer is taken, then a
  Japanese one.
- **`.cps`**: what the slot makes of that, 64 bytes and the four memories; `cartridge.h` has the layout.

| Game | Set for the CPS Changer | Arcade sets taken |
|---|---|---|
| Tenchi wo Kurau II (Warriors of Fate) | `wofch` | |
| Street Fighter Zero (Alpha) | `sfzch`, `sfach`, `sfzbch` | |
| Final Fight, The King of Dragons, Captain Commando, Knights of the Round, Street Fighter II' and Turbo, Adventure Quiz Capcom World 2, Muscle Bomber (Slam Masters) and Duo | the arcade's boards | all of MAME's versions |

All 57 of MAME's sets of these games are in the table.

## Controllers

The two games for the console read all of a Super Famicom controller. The arcade's boards want coins, which Select puts in, and have their buttons on Y, X and
L with the second and the third also on B and A. Street Fighter II's kicks are B, A and R. Players 3 and 4 play where the board has plugs for them.

"Free play" sets the switch of the boards that have one. The others keep it in their EEPROM, with their own test menu.

## Open

- The boards' other switches (difficulty, lives) stand as they left the factory.
- The switch for the test menu and the service button.
- The filters behind the QSound chip and the YM2151.
- The registers of the CPS-A at the instant when it reads them: here all of a line has those of its start.
- The raster interrupt of the later CPS-B, which none of these games asks for.

## Checked

- `tests/roms/cpschanger`: two boards of our own, one of each kind of sound, and tables of our own in place of the QSound chip's ROM: the memories, the
  CPS-B's product, the DMA's time, the three scrolls and the sprites turned, in blocks and hidden, the waving by the line, both kinds of sound, the EEPROM,
  the Kabuki, all the controllers' lines.
- `[cpschanger]`: the file, the Kabuki, thirteen games with their controls, and a state gone back to (local). `[cps1_video]`, `[msm6295]`, `[qsound]` and
  `[nmc93c46]`: the chips.

## Sources

- MAME's `src/mame/capcom/cps1.cpp`, `cps1_v.cpp`, `cps1.h`, `src/mame/shared/kabuki.cpp`, `src/devices/sound/qsoundhle.cpp` (BSD-3-Clause).
- jtcores' CPS-1 (GPL-3.0), which was made from the boards: the colours' levels, the DMA's time, the sound's mix.
