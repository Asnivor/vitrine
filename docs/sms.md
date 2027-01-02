<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sega Mark III, Master System and Game Gear (`sms`)

Sega's console of 1985, which followed the SG-1000 (`sc3000`) and plays its games; from 1986 the Master System in America and Europe, and in 1990
the smaller Master System II. The Game Gear of the same year is that console to hold in the hand, with more colours.

## The models

| Model | Video chip | What sets it apart |
|---|---|---|
| Master System (America, Europe) | 315-5124 | a ROM of its own, card slot, reset button |
| Master System II (America, Europe) | 315-5246 | a game built in, no card slot or reset button; pictures of 224 lines |
| Mark III (Japan, 1985) | 315-5124 | no ROM; FM Sound Unit as an extra (a setting, on at first) |
| Master System (Japan, 1987) | 315-5124 | FM sound, rapid fire and the 3-D glasses' adapter built in |
| Samsung Gam\*Boy, Gam\*Boy II (Korea) | 315-5124, 315-5246 | Japanese cartridge slot; no FM sound |
| Game Gear, Game Gear (Japan) | 315-5377 | a screen of 160 by 144 dots, 4096 colours, stereo in the headphones, a socket for a cable |

The American and Asian ones have 262 lines and a Z80A at 3.58 MHz, the European 313 lines and 3.55 MHz. Tec Toy's Brazilian consoles are the
American ones to a game: Brazil's PAL-M has 60 pictures a second.

**The console's ROM** checks a cartridge and shows Sega's screen, and some hold a game. The setting takes any of the nine that are dumped. The Game Gear's is in some of them only and shows a line about Sega's licence: it is off
until chosen. Without
its file, or with "None", the cartridge starts at once with the stack where the ROMs leave it.

## The machine

- 0000-BFFF is the cartridge, or the console's ROM; port 3Eh switches each of them, the RAM and the controller ports on and off. When two are on at
  once their bits are put together. C000-DFFF is 8K of RAM, again at E000. Writes to its last bytes set the cartridge's banks too, and the ROM's.
- The ports go by their upper two bits; the Japanese Master System looks at the whole address of those above C0h and below 40h.
- The **video chip** is `devices/video/sega315_5124`, with an SN76489 in it with Sega's noise (16 bits).
- **FM sound** is a YM2413 at F0h and F1h. F2h chooses: the tones, FM, neither, both; its upper bits read a counter of the picture's lines.
- Japanese consoles read a controller pin that they drive themselves as low, others as they drive it. Games find the region by that.
- RAM starts with F0h on the Asian models, with noughts on the others.

## The Game Gear

- Its **screen** shows the middle 160 by 144 dots of the video chip's picture, which stays the size it is. A dot is a little wider than high.
- **Colours** have twelve bits, in two bytes; the first waits in the chip until the second comes. The chip's old modes use them too.
- **Ports 00h to 06h** are the Start button and the region, the socket with its seven lines and a serial line, and a register that puts each voice of
  the sound on the left, the right or both.
- **The socket** has nothing on it. Its lines read back as they are set, and a byte that is sent takes its time and goes nowhere. Two consoles can't be
  joined yet.
- **As a Master System.** One pin of the cartridge tells the console to be one: the ports and colours are that console's then, Start is its Pause
  button, and three dots of the picture become two both ways, by stripes of colour across. Sega's adaptor did this for Master System cartridges and
  over fifty Game Gear cartridges do it themselves. The core knows those by their image, the Master System games in its table, and any other
  file by the ending `.sms`.
- **Slow LCD**, a setting, mixes each picture with the one before it, as the real screen did.

## Cartridges

The board comes from a table by the image's SHA-1, from the maker's checksum for Codemasters', and else is Sega's own: three banks of 16K and up to
32K of RAM. The others are Codemasters', the Korean ones (Zemina's with 8K banks, Nemesis, Janggun, HiCom's and others' collections), the 4 PAK and the
one without banks. The Game Gear's are Sega's and Codemasters' too, and its five baseball games have a serial memory (93C46) instead of RAM.
An image's extra 512 bytes from a copier are left off.

What a cartridge's battery kept is saved for each cartridge by itself. All have the RAM, battery or not: a game without it never asks.

## Playing

- **Pad**: arrows with Z and X, or the first gamepad; the second gamepad is player 2. Return or Start is the console's Pause button. Rapid on the
  Japanese one: hold C (or Y) and press a button to turn its rapid fire on or off.
- **Light Phaser**: the mouse points, its left button fires. The games that need it get it by themselves.
- **Paddle Control**: the mouse's place across, the left stick or the arrows.
- **Sports Pad**: rolled with the arrows or the pad. The export way changes at TH. The "Sports Pad (Japan)" choice uses
  the Japanese pad's timed five-step read, from MAME's `sportsjp.cpp`.
- **Game Gear**: the same keys; Return or Start is its Start button. A second pad works with Master System cartridges.
- **3-D glasses**: they are worn while a game opens one eye after the other (eight turns at FFF8h, at most four frames
  apart, start it; thirty frames without one end it), so no table of games is needed. The left eye's picture shows,
  without the flicker; a setting chooses the right one's, both for red and cyan glasses, or both in turns.
- **Signal**: the picture as the console makes it, or as a television shows it (`devices/video/tv_decoder`, "RGB machines"). Three
  dots last two cycles of the colour carrier, on a PAL console six dots five. The Game Gear has no such lead.

A setting for each port overrules what the game's entry says.

## The two chips

The first console's chip has no picture of 224 lines and masks a table's address where the later one doesn't. Micro Machines and other late games
of Codemasters need the later one: on the first their titles are torn, as they are on the real console. Choose a Master System II for them.

## Open items

In the issue tracker, under [`core: sms`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+sms%22).

## Checked

- `tests/roms/sms`, a cartridge of our own: both memories, the old modes and Sega's, interrupts, banks, the cartridge's RAM, region, FM sound, light
  gun, every button. `gg.bin` beside it is the Game Gear's: its ports, its socket, its colours line by line, its sides of the sound.
- `[sega315]`: the video chip by itself. `[sms]`: cartridges of each board and controller, each console's ROM (local).
- By eye: sixteen cartridges, among them Sonic, Phantasy Star, Ultima IV and Korean ones on each of their boards, on the consoles that they are for.

## Sources

MAME's `src/mame/sega/sms.cpp`, `sms_m.cpp`, `src/devices/video/315_5124.cpp`, `src/devices/bus/sega8/`, `src/devices/bus/sms_ctrl/` and
`hash/sms.xml`, `hash/gamegear.xml` (BSD-3-Clause and CC0).
