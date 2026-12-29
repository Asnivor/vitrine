<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The consoles worker's progress

Kept so that the work can be taken up again; removed when the group is done. Branch `cl/consoles`.

| Step | State |
|---|---|
| 1. One-chip games: `mps7600`, `mm57100` | built and looked at |
| 1. PC-50x cartridges | wait until the AY-3-8500 family (`pong`) is merged. PC-501 is an AY-3-8610, 502 motorcycles, 503 an AY-3-8710, 504 a race, 505 a submarine, 506 a wipeout, 507 and 508 shooting |
| 1. Telstar Arcade, Color TV-Game, TV Jack, TV Game System 10, SN76460 | can't be built: see `wanted-media.md` |
| 2. LED handhelds: `tms1000` (64 games), `b6000` (Mattel's 5) | written, build asked for |
| 2. Fluorescent games on HMCS40, uCOM-4 and MELPS 4 (`vfdgames`, 55 models) | 51 done; Frogger, Jungler, Turtles and Stargate written |
| 2. Games with lamps and LEDs on uCOM-4 (`ucom4`, 5 models) | written, build asked for |
| 2. Games on COP400 (`cop400`, 20 models) | written, build asked for |
| 2. Games on PIC (`pic165x`, 13 models) | written, build asked for |
| 2. Games on MM5799 (`mm5799`, 7 models) | written, build asked for |
| 2. Games on MN1400 (`mn1400`, 2 models) | written, build asked for |
| 2. Wildfire on AMI's S2150 (`amis2000`) | written, build asked for |
| 2. Scrabble Lexor on MB8841 (`mb8841`) | written, build asked for |
| 2. TMS1000 games with parts beside the chip or a fluorescent drawing | open |
| 3. Channel F (`channelf`, 7 models) | written, build asked for |
| 4. Studio II, Visicom, MPT-02 (`studio2`) | written, build asked for |
| 4. Game Machine (`gamemachine`) | written |
| 4. Super Vision 8000 (`sv8000`) | written |
| 5. Atari 2600 (`atari2600`) | written; the Supercharger's tapes: build asked for |
| 5. VC 4000 family (`vc4000`, 5 models) | written |
| 5. Elektor TV Games Computer (`tvgc`, 2 models) | written |
| 5. Odyssey 2 and Videopac (`odyssey2`, 6 models, 3 modules) | written |
| 5. Champion 2711 (`champion2711`) | written |
| 5. Intellivision (`intellivision`, 4 models, voice, computer) | written |
| 6. Game & Watch (`gamewatch`, 56 models) | written |
| 6. Other LCD games (`lcdgames`, 104 models) | written |
| 6. Microvision (`microvision`) | written |
| 6. K-2-8 (`k28`) | done; all five modules tried by hand: each speaks and spells its own words |
| 6. Quiz Wiz Challenger (in `tms1000`) | written, build asked for |
| 6. LK-3000 | see No. 25 below |
| No. 32 Select-A-Game (`selectagame`) | written, build asked for |
| No. 35 Adventure Vision (`advision`) | written, build asked for |
| No. 36 Arcadia 2001 family (`arcadia`, 5 models) | written, build asked for |
| No. 37 ColecoVision (`coleco`, 3 models) | written, build asked for |
| No. 38 Atari 5200 (`atari5200`, 2 models) | done: `[atari5200]` passes, all 101 cartridges start |
| No. 39 Vectrex (`vectrex`, 2 models) | done: the test ROM and `[vectrex]` pass |
| No. 34 Cassette Vision (`cassvisn`) | done (b599659): the eleven dumped cartridges play; the twelfth isn't dumped |
| No. 40 My Vision (`myvision`) | done: the test ROM and all four cartridges pass |
| No. 45 Othello Multivision (in `sc3000`, 2 models) | done: the test ROM passes |
| No. 48 PV-1000 (`pv1000`) | done: all thirteen cartridges play in the right colours |
| No. 51 Super Cassette Vision (`scv`, 2 models) | done: all thirty cartridges start |
| No. 43 Videopac+ G7400, Jopac JO7400 | done with `odyssey2` |
| No. 57 Dina, Personal Arcade; the Onyx prototype (in `coleco`, 3 models) | done: the built-in game and cartridges play; the SG-1000 mode isn't documented, and the Pencil II is a computer |
| No. 49 Digi Casse, No. 50 Super Micro, No. 54 Halcyon | not dumped (`docs/wanted-media.md`) |
| No. 47 Compact Vision TV Boy (`ctvboy`) | done: all six cartridges play |
| No. 52 Game Pocket Computer (`gamepock`) | done: `[gamepock]` and the test ROM pass |
| No. 53 BBC Bridge Companion (`bbcbc`) | done: `[bbcbc]` and the test ROM pass |
| No. 55 Mark III / Master System (`sms`) | done: `[sms]` and the test ROM pass |
| No. 61 Atari 7800 (`atari7800`) | done: the pictures of all 86 cartridges looked at; five had the wrong banks, since corrected |
| No. 64 Video Art (`videoart`) | done: the test ROM passes; the corrected `[videoart]` test is to be run |
| No. 70 Socrates (`socrates`) | done: the test ROM and all eight cartridges |
| No. 59, 62, 65, 67, 68, 69, 71 (video tape consoles, Animator 2000) | not dumped (`docs/wanted-media.md`) |
| No. 44 Famicom / NES, No. 60 Disk System (`nes`) | built; a tour of a cartridge of each board looks right; faults of the disk side corrected; test ROM pinned |
| No. 72 Mega Drive (`megadrive`) | done: a tour of 55 cartridges looks right; Sampras Tennis finds its J-Cart pads at 3FFFFEh, to be built again; test ROM pinned |
| No. 82 Game Gear (in `sms`, 2 models) | done: 36 cartridges looked at, both modes; test ROM pinned; no link cable |
| No. 75 Atari Lynx, Lynx II (`atarilynx`, 2 models) | done (5faa45f) |
| No. 79 Game Master | done (5faa45f) |
| No. 91 Mega Duck | done (5faa45f) |
| No. 81 Neo Geo AES | done (5faa45f) |
| No. 83 Super Famicom / Super NES | console, all chips (the ST018 plays its game), Sufami Turbo and Satellaview packs; the games with chips looked at (6fda4e7) |
| No. 86 CD-i (`cdi`, 2 models) | done (b599659): test ROM pinned, the local discs start |
| No. 87 Mega-CD (in `megadrive`, 12 models) | done (b599659): five discs start, Sonic CD played; test ROM pinned |
| No. 93 Pico (`pico`, 3 models) | done (b599659): thirteen books in the tests; test ROM pinned |
| No. 98 Copera (`pico`, model `copera`) | done: test ROM pinned; no book of it is at hand |
| No. 99 Super Game Boy (a cartridge of `snes`) | done (b599659): both versions, frames, colours and the menu; digests pinned (2f62d43) |
| No. 89 VIS (`vis`) | done (b599659): test ROM pinned |
| No. 90 Picno, Picno 2 | waits for the H8's program (`docs/wanted-media.md`); MAME's driver is a skeleton, and Konami's chip isn't documented |
| No. 94 LaserActive (2 models of `megadrive`) | Sega's module with CDs, cartridges and LaserDiscs (`.mmi`) done, with two test ROMs and a disc of our own, pinned; a real LaserDisc's image is still to be tried whole. Open: LD-ROM² needs NEC's module, so the PC Engine first; the player, the image and the mixing are shared code already (`devices/storage/optical/laserdisc`) |
| No. 102 32X (3 models of `megadrive`) | done: the SH-2 (`devices/cpu/sh2`), a test ROM and boot ROMs of our own, pinned; Doom, Kolibri and others play. No CD of it is at hand |
| No. 96 3DO (`threedo`, 4 models) | done (b599659): four discs, test ROM pinned; no PAL or Japanese models |
| No. 97 Jaguar (`jaguar`, 2 models) | done (b599659): test ROM pinned, the local cartridges looked at |
| No. 25 LK-3000 (`lk3000`) | done (b599659): the calculator calculates; test ROM pinned |
| No. 25 K-2-8 of 1981 (`k28o`) | done (b599659): digest pinned (2f62d43) |
| No. 100 Neo Geo CD (`neogeocd`, 3 models) | done: test ROM and disc pinned; Puzzle Bobble and League Bowling play on all three (the front and the top loader wait for Start) |
| No. 103 CPS Changer (`cpschanger`) | done, seen by eye 29 December |
| No. 110 Virtual Boy (`vboy`) | done, seen by eye 29 December |
| No. 124 WonderSwan, WonderSwan Color, SwanCrystal (`wonderswan`) | done, seen by eye 29 December |
| No. 121 Neo Geo Pocket, Neo Geo Pocket Color (`ngp`) | done, seen by eye 29 December |
| No. 118 Game.com (`gamecom`) | done, seen by eye 29 December |
| No. 108 Denshi Mangajuku (`mangajuku`) | done, READY sent |
| No. 119 Dreamcast VMU (`vmu`) | done, READY sent |
| No. 111 Jaguar CD (`jaguar`, 2 more models) | written; Baldies and Primal Rage play; last build asked for |
| No. 105 PC-FX (`pcfx`) | done; its own disc and thirteen games tried on 29 December. Chip-chan Kick! can be played, but its title is in the wrong bands and lines flicker where it splits the picture; Same Game FX wants the PC-FXGA |
| No. 104 Saturn (`saturn`) | done; its own test ROM and sixteen discs tried on 29 December, all start. Faults in the pictures of Dragon Force, Radiant Silvergun and perhaps Panzer Dragoon: docs/saturn.md, Open |
| No. 112 Casio Loopy (`loopy`) | done: the test ROM's pictures and all eleven cartridges looked at, Gloopy's laboratories run (docs/loopy.md) |
| No. 113 Super A'Can (`supracan`) | done: the eleven cartridges at hand start, seen by eye 29 December |
| No. 107 R-Zone (`rzone`) | done, seen by eye 29 December |
| No. 74, 120 Game Boy, Pocket, Light, Color (`gameboy`, 4 models) | done (5faa45f) |

Mattel's Football and its kin (`mfootb`, `autorace`, `misatk`, `mbaseb`, `gravity`) have a Rockwell B6100, not a TMS1000.

Asked for as well: the Famicom's Datach Joint ROM System with its barcode reader and the Barcode Battler II's lead (in `nes`), and the Super Famicom's
interface for a Barcode Battler II (in `snes`): done, all seven Datach cartridges start, Dragon Ball Z takes cards, and Lupin III's own routine reads them.

Wanted media: No. 84 Barcode Battler (either model's NEC microcomputer): no dump within reach on 28 December 2026, so it waits.

Decided on 28 December 2026: No. 106 PlayStation is another worker's (core id `psx`), and No. 123 PocketStation waits until that is in; No. 104 Saturn is
to be done in software on one thread, in its turn; No. 116 Nintendo 64 and No. 125 64DD wait for the user's answer; No. 122 Dreamcast isn't started now.
No. 101 Playdia waits, as no verified dump of its two controllers is known.

Halted on 29 December 2026 after the Saturn, as the user wishes; the main session takes the work over. Not started: No. 114 Sawatte Pico (no
ROM known to MAME), No. 115 Pippin, No. 134 Game Boy Advance, No. 151 PSP. No. 117 Sufami Turbo is in `snes`. Waiting: No. 122 Dreamcast, No. 101 Playdia (dumps), No. 116 and 125 Nintendo 64 and 64DD (the
user's decision), No. 123 PocketStation (after `psx`).
