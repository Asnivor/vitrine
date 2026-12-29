<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Watara Supervision (`svision`)

**Status:** works. Every cartridge of the local set (67 games, four other dumps and the TV-Link's) starts and plays. The
link port and the TV-Link are open. No firmware: the machine has none.

The Supervision (1992) was Watara's rival to the Game Boy at half its price, sold under many names (Quickshot, Hartung,
Travell Mate). There is one machine inside them all, so there is one model.

## Sources

Kevin Horton took the machine apart with a logic analyser and wrote down what he measured: "Supervision Reverse Engineering
Notes", V4.00, 20 December 2011 (`blog.kevtris.org`; a copy in the `GrenderG/supervision_reveng_notes` repository). The core
follows it. The first version followed Potator (The Unlicense) and MAME (`svision.cpp`, `svis_snd.cpp`), which differ from
each other and, in these points, from the measurements:

| | Measured, and here | MAME | Potator |
|---|---|---|---|
| tone | 125,000 / (f + 1) Hz | f, not f + 1 | as measured |
| duties | 12.5, 25, 50, 75% | 87.5, 75, 50, 28% | the last is 25% |
| noise | a table of 16 divisors, 8 to 131,072 clocks; 15 bits or 7, set to ones | 256 (n + 1); 14 bits or 7 | 8 << n; 15 bits or 7 |
| a sample's nibble | 256, 512, 1,024 or 2,048 clocks | 256 to 1,024 in equal steps | as measured |
| mixing | added and cut at 15 on each side | added | added |
| screen | a scan of its own, 39,360 clocks a field | drawn at once each frame | the same |
| timer at 0 | an interrupt at once | counts 256 | counts 256, for *Dancing Block* |
| copy to the video RAM | five bytes in six clocks, the processor has the sixth | none | at once |

*Dancing Block* plays with the timer as measured, so whatever that emulator needed its 256 for isn't needed here.

Two things aren't in the notes. Bit 2 of 2026h lets the sample's interrupt through and bit 1 the timer's (both emulators;
the notes have one bit for both). The banks of the one 512K cartridge, *Journey to the West*, are Potator's.

## The machine

A 65C02 at 4 MHz (here the W65C02S, with the bit instructions) and one chip for everything else.

| Address | |
|---|---|
| 0000-1FFF | 8K of RAM |
| 2000-3FFF | registers; the chip uses 2000-202F |
| 4000-5FFF | 8K of video RAM |
| 6000-7FFF | nothing: reads give the address's high byte |
| 8000-BFFF | a 16K bank of the cartridge |
| C000-FFFF | the cartridge's last 16K |

| Register | |
|---|---|
| 2000-2003 | screen: X size, Y size, X scroll, Y scroll; again at 2004-2007 |
| 2008-200D | copy to the video RAM: source, target, length in sixteens (0 is 256), start with bit 7 |
| 2010-2017 | the two square waves: frequency low and high, volume with duty, length |
| 2018-201C | samples: address, length in sixteens, rate with sides and bank, start with bit 7 |
| 2020 | keys, a pressed one reads 0: Right, Left, Down, Up, B, A, Select, Start |
| 2021, 2022 | link port: direction and data. Nothing is plugged in, so a pin reads (direction or data) |
| 2023 | timer; reading 2024 clears its interrupt |
| 2025 | reading it clears the sample's interrupt |
| 2026 | bit 0 NMI, 1 timer's interrupt, 2 sample's interrupt, 3 display, 4 slow timer, 5-7 the bank |
| 2027 | bit 0 the timer has ended, bit 1 the sample has |
| 2028-202A | noise: rate with volume, length, control; again at 202C-202E |

**Frame.** The NMI comes every 65,536 clocks (61.04 Hz), from the same prescaler that counts the sounds' lengths. It knows
nothing of the screen. Vitrine's frame is that period.

**Screen** (`src/devices/video/svision_lcd`). 246 clocks a line and 160 lines a field, on a scan of its own that a write of
2026h starts again. Each frame shows the glass as it stands at its end. Lines are 48 bytes of memory apart (96 if the X size
is over C3h), and the address 1FE0h, the 170th line's, is taken for 0. The machine really sends one bit of a dot in each of
two fields; here a field draws both.

**Sound** (`src/devices/sound/svision_sound`). The chip takes the bus for one clock for each byte of a sample.

**The cartridge** starts the machine by itself. 16K to 512K, in banks of 16K that wrap. The real machine has no power
without one; here the processor reads NOPs and the screen stays blank. Over 128K, the bank is bit 5 of 2026h with the link
port's four pins above it.

## Controls

Arrows, `Z` (A), `X` (B), Backspace (Select), Return (Start), and the same on a gamepad with its stick.

## Tests

`[svision_lcd]`, `[svision_sound]` and `[svision]` (small cartridges of our own; three real games where they are present).
The test ROM is in `tests/roms/svision`.

## Every cartridge tried

Run with Start pressed at intervals, and the pictures looked at (28 December 2026).

| Cartridge | Size | What it does |
|---|---|---|
| 2in1 | 64K | logo, then Block Buster playfield |
| 2in1a | 64K | logo, then gameplay scene (Hash Blocks + Eagle Plan) |
| alien | 64K | logo, then mountain title/gameplay with score |
| balonfgt | 64K | logo, then Balloon Fight playfield |
| blockbus | 64K | logo, title, high-score board, then Block Buster playfield |
| brainpow | 64K | logo, then Brain Power puzzle grid |
| bubbwrld | 64K | logo, then Bubble World platform playfield |
| carrier | 32K | logo, then Carrier Sokoban room |
| cavewond | 64K | logo, then Cave Wonders stage select |
| challtnk | 64K | logo, then Challenger Tank playfield; Start pauses |
| chimera | 64K | logo, then Chimera maze playfield; Start pauses |
| chinesch | 64K | logo, then Chinese Checkers board |
| classcas | 64K | logo, then Classic Casino slot machine |
| climber | 32K | logo, then Climber platform playfield |
| crsshigh | 64K | logo, then Cross High road scene |
| crystbal | 64K | logo, then Crystball breakout playfield |
| crystbala | 64K | earlier dump: logo, then Crystball playfield |
| danceblk | 32K | logo, then Dancing Block puzzle grid |
| dhero | 64K | logo, then Delta Hero platform scene (Life Force 98) |
| dreamwld | 64K | logo, then Dream World platform |
| eaglplan | 64K | logo, then Eagle Plan shooter; Start pauses |
| earthdef | 64K | logo, then Earth Defender shooter |
| fatcraft | 64K | logo, then Fatal Craft stage one shooter |
| fcombat | 32K | logo, then Final Combat shooter |
| fcombata | 32K | alternative dump: logo, then Final Combat shooter |
| galaxy | 64K | logo, then Galaxy Fighter shooter |
| galcrus | 64K | logo, then Galactic Crusader shooter |
| gp | 64K | logo, title, then Grand Prix race track |
| happyp | 64K | logo, then Happy Pairs card board |
| happyrac | 64K | logo, then Happy Race maze; Start pauses |
| hashbloc | 64K | logo, title, menu, then Block Buster-like playfield; Start pauses |
| herohawk | 64K | logo, title, menu, then Hero Hawk maze playfield |
| herokid | 64K | logo, then Hero Kid platform |
| honeybee | 64K | logo, then Honey Bee maze |
| jackyluc | 64K | logo, title, then Jacky Lucky platform playfield (a blank transition between) |
| jagbombr | 64K | logo, title, Stage 1 ready, then Jaguar Bomber road playfield; Start pauses |
| johnadv | 64K | logo, then John Adventure platform |
| jrnywest | 512K | Magnum board: Chinese/English title, then scene |
| juggler | 64K | logo, then Juggler platform |
| kabiisl | 64K | logo, then Kabi Island playfield |
| kitchenw | 64K | logo, then Kitchen War platform |
| kungfust | 64K | logo, then Kung-Fu Street fighting |
| linear | 64K | logo, Linear Racing title/ACT menu; Start opens the pause screen |
| maginx | 64K | logo, title, then Magincross shooter playfield; Start pauses |
| mattablt | 64K | logo, then Matta Blatta shooter |
| mjleitai | 64K | logo, then Mahjong table playfield |
| olympict | 64K | logo, then Olympic Trials track with READY and play |
| p52sea | 64K | logo, then P-52 Sea Battle playfield; Start pauses |
| pacboy | 64K | logo, then PacBoy maze playfield |
| pacificb | 64K | logo, then Pacific Battle puzzle board |
| penguinh | 32K | logo, then Penguin Hideout puzzle |
| policebu | 64K | logo, then Police Bust playfield |
| popoteam | 64K | logo, then Popo Team platform |
| pyramid | 32K | logo, then Pyramid puzzle board |
| recycled | 64K | logo, then Recycle Design puzzle |
| sblock | 32K | logo, then Super Block puzzle tower |
| scaffold | 64K | logo, then Scaffolder platform |
| skong | 64K | logo, then Super Kong platform |
| soccerch | 64K | logo, mode/team select, then match screen (Spain vs Russian) |
| sonnyxpr | 64K | logo, then Sonny X'press side-scrolling playfield |
| sonnyxpra | 64K | prototype dump: logo, then Sonny X'press playfield |
| spang | 64K | logo, then Super Pang playfield |
| spcfghtr | 64K | logo, title with ENTER 01, then Space Fighter playfield (a blank transition between) |
| sssnake | 64K | logo, title, level ready, then SSSnake playfield (uses the 0x1FE0 window wrap) |
| tasac | 64K | logo, title, then Tasac 2010 Space Invaders-style playfield |
| tennis92 | 64K | logo, then Tennis Pro '92 court |
| thunter | 64K | logo, then Treasure Hunter playfield |
| thuntera | 64K | earlier dump: logo, then Treasure Hunter playfield |
| tshoot | 64K | logo, title, then Thunder Shooting playfield; Start pauses |
| tvlink | 64K | TV-Link cartridge: displays its TV-LINK IS PLAYING screen; TV Link hardware not emulated |
| untchble | 64K | logo, then Untouchable shooter |
| wittycat | 64K | logo, then Witty Cat platform |

## Open items

- The link port between two machines, and the TV-Link (its own ROM, `tvlink/9307kba-1.u2`, isn't used).
- The greys are MAME's. The glass is as slow as the Mega Duck's (a dot goes half of its way in a picture), by eye; "Slow LCD"
  turns that off.
- A copy to anywhere but the video RAM does nothing here. On the real machine it fails and spoils the RAM.
- The size and scroll registers' start values aren't known; every game sets them.
