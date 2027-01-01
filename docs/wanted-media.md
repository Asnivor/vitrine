# Wanted: firmware, media and documents we could not find

**Status:** a running list. Add a line when a core's work stops for want of a file; take the
line out when the file has turned up and the core uses it. Nothing here is ever
committed: all of it is local test material.

MAME's lists mark a program `supported="no"` when MAME can't run it. That doesn't mean that it wasn't dumped: look for the
SHA-1.

## Firmware (ROM dumps)

| Machine | What | Why |
|---|---|---|
| North Star Advantage | the keyboard and drive controller's program, `advantage_8035_rom.bin` (`e2ba0f7d426bf4441c2dc19a3d5dbc52c2834ea4`) | the machine is built (29 December 2026) with a stand-in of ours, which passes North Star's own tests; the real program would settle its timing |
| FM R-50 | its ROMs | not found |
| NEC PC-8201A | the American machine's ROM | the one here (`pc8201rom.rom`, MAME's) is a German machine's, and T-Word and The Ultimate ROM II refuse it. They start on the PC-8201 |
| Atari ST Book | its own TOS: 256K, version 2.08 (or 2.06 of an early machine) | never dumped, says MAME; the ordinary TOS 2.06 isn't it. Its start-up code, ROM disk and registers are listed at github.com/sarnau/AtariSTRomListings, without GEMDOS, VDI, AES and desktop |
| MEGA65 | a version of the closed ROM older than 920413 | *Metris* 1.10 calls an entry that newer ones no longer have |
| Socrates Saitout: its speech module | `speech_fra_internal.bin`, 8K (`43a3ac3f8206a3bd11d9ac8bac1e93031f935523`), and `speech_fra_vsm1.bin`, 16K (`a2738a017b8257fe0f82731883e90d87a7232560`) | dumped in October 2026, in `socratfc` from MAME 0.290 on; only the 0.289 set was found |
| Superkubiki (Elektronika) | `im-20`, 4K (`3815b52ff69891d9a4915e4ad396114404cb608c`), and `supkubik.svg` (`2ac980f6b0c01bbada162c4f826684a932532c61`) | in `supkubik`, new in MAME 0.290; only the 0.289 sets were found |
| Game & Watch *Blackjack*, *Zelda* and *Climber* | newer dumps of the melody ROMs, 256 bytes each: `bj-60.melody` (`44d630902e2666c23208f0fd4887262adec9e659`), `zl-65.melody` (`44899ff1c31cf69b105ed83a8bb6576551649379`), `dr-802.melody` (`62c05338f42e283030c2d847384037817398890b`) | not in MAME 0.289's sets, which have the older dumps; the games play with those |
| Acorn Risc PC | RISC OS 3.70: `1203,191-01.bin` (`9abc9ddb183a7747d5c6da528538626885987998`) and `1203,192-01.bin` (`9a86597c54466eb3b76188274f577a5e6f56c155`), 2 MB each | not found; 3.50, 3.60 and 3.71 are here |
| Heathkit ET-3400A | its monitor, part 444-76, 2K (`e34cf4a92e3732ea7e6292762d96e880bbc86f22`) | not found; the ET-3400's is here |
| Roland MT-32 | control ROM 2.03, 128K (`5837064c9df4741a55f7c4d8787ac158dff2d3ce`) | not found; 1.04 to 1.07, Blue Ridge's, 2.04, 2.06 and 2.07 are here |
| Konami Picno, Picno 2 | `hd6435328f10.u5`, 32K (`d4ab3e932fd513f0ef9d9f03097e59a8d3baffdc`, and `9aa7672738f6b7d82557792ce12cd70335278673` for the Picno 2) | dumped, but every copy of the sets found lacks it |
| Epson QX-16 | the BIOS of the two-floppy model | not found; the copies in circulation (`bios2.26h.bin`) are the hard disk model's, which is here |
| NEC PC-9821 | the first model's true ROM (1992, 80386SX) | the copies in circulation, MAME's `pc9821` among them, are of an altered PC-9801BX4 |
| Sanyo MBC-555 | the keyboard's 8049 dump | a mask ROM that nobody has dumped well; the keyboard is modelled by behaviour, and works |
| Torch Z80 card (BBC Micro) | `cccp094.rom`, the CCCP 0.94 ROM | only CCCP 1.02 was found, and the card works with it; mdfs.net/System/ROMs/Torch lists 0.94 but the file is gone |
| Telstar Arcade (Coleco), cartridges 1, 3 and 4 | the inner ROM (512 words of 13 bits) and PLA of the MPS 7600-002, -003 and -004 | the dies of -001 and -002 are photographed (Sean Riddle), but no reading was found. Without one only the 001's games can be played (`mps7600`) |
| Nintendo Color TV-Game 6, 15, Racing 112, Block Kuzushi, Computer TV Game | a die photograph or schematic of the Mitsubishi M58815P and M58816P and their successors; the Computer TV Game's ROM | only descriptions of the games were found |
| Bandai TV Jack 1000 to 5000, Epoch TV Game System 10 and TV Block | which chips they have, and anything about those that aren't General Instrument's | nothing was found |
| Barcode Battler (Epoch) | the program of either model's NEC microcomputer | no dump found |
| Splice Vision (Splice, Brazil) | `placa1_bios.bin`, 8K | in MAME's set `splice`; asked for |
| Digi Casse (Bandai) | each cartridge's processor ROM and a picture of its LCD | not dumped, as far as was found |
| Super Micro (Palmtex, Home Computer Software) | each cartridge's microcontroller | not dumped, as far as was found |
| Halcyon (RDI) | its ROMs, those of its cartridges and its LaserDiscs | not dumped, as far as was found |
| Games with video tapes: VideoSmarts and its kin (Connor), Action Max, Video Challenger, Family Driver, Interactive Vision, Terebikko | their controllers' ROMs, and recordings of the tapes with the signals that the consoles read (flashes, lines in the picture, tones) | none found; a transfer from a video recorder often loses those signals |
| Etch A Sketch Animator 2000 (Ohio Art) | its ROM and those of its four cartridges | not dumped, as far as was found |
| OMNI Entertainment System (Milton Bradley) | the ROMs of its two processors (MP3493, MP3494) and recordings of its tapes | nobody has dumped them |
| SN76460 consoles | Texas Instruments' data sheet | not found |

## Media (disks, tapes, cartridges, programs)

| Machine | What | Why |
|---|---|---|
| HP-85, HP-86 | more tape and disk images | series80.org's programs are here, from the Internet Archive (28 December 2026): two whole packs and some 350 single programs; kaser.com refuses scripts |
| Commander X16 | `.crt` cartridges and games | the forum refuses scripts |
| Fujitsu FM-11 | programs of its day on disk (business software, games) | the systems are here: Fujitsu's OS-9 Level II and F-BASIC V5.0 (nanno.bf1.jp), CP/M-80 for the Z80 card, and the free NitrOS-9, CP/M-86 and MS-DOS |
| EACA Genie III | NEWDOS/80 system disks of its own, Scripsit, NEWBASIC (MAME's list `genie3_flop`) | not needed to use it: the machine is built and starts CP/M 2.2 and G-DOS 2.1 and 2.4 |
| Prológica CP-500 | disks: `DOS500.zip`, `RapidOS.zip`, `CLONE.zip`, `PAINTER.zip` | they were at mdutra.com/files; neither classiccmp.org's copy nor the Internet Archive's has them. The older copy (`mirrors/mdutra/Old`) gave the ROM, which is ours, and the CP-500/M80's: its BASIC is the same, its character generator is 4K. The M80's circuit diagram or technical manual would let us build that model |
| Olivetti M10 | programs | none found |
| DEC Rainbow | a whole CP/M-86/80 1.1 dump | MAME's `cpm8011` lacks sector 5 of tracks 1 and 2, in the loader and the directory. `cpm8680r.zip` from the Unofficial CP/M Web Site (28 December 2026) has only files, and of another version, so it can't fill them. Version 2.1 works |
| Husky (the first, 1981) | programs | none found; the Hunters have some. Three disks of the FS/3, a later MS-DOS machine, are here with its BIOS |
| Robotron A 7100 | a disk of SCP 1700, their CP/M-86 | TOSEC has names for some, but the copies on the Internet Archive lack them. The A 7150 has MUTOS 1700 and DCP 3.20 |
| Sharp MZ-5500 | MAME's list `mz5500_flop`: CP/M-86 and four MS-DOS disks (`msdos211_5500.zip` and `msdos211_5500o.zip` fit the machine) | the list is of July 2025, and the collections on the Internet Archive (up to MAME 0.228, and `mame-sl`) are older. The technical reference is here |
| Sanyo MBC-555 | a flux dump of Major Motion (MichTron), or a clean unprotected copy | the TeleDisk dumps marked `[cp]` hold only pieces of the protected track 1, and some of their other sectors are damaged or missing |
| Pioneer LaserActive | whole captures (`.mmi`) of more discs: Mega LD and LD-ROM², Japanese and American | here since 29 December 2026: *Vajra* (Japan, LD-ROM²) and *Ghost Rush!* (America, Mega LD), about 30 GB each, in `tests/data/local/consoles/laseractive`. *Ghost Rush!* plays |
| Dick Smith Super-80 | MAME's list `super80_quik` (283 programs) | the tapes and disks are here; this list is newer than the collections on the Internet Archive |
| Bandai Pippin: *L-Zone* | the Pippin disc | the one that circulates is the Windows version of 1993, which the console refuses |

## Documents

| Machine | What |
|---|---|
| Franklin Ace 1000 | the technical manual (the User's Reference Manual is here, and the technical manual of the Ace 2000 series) |
| Epoch Cassette Vision | "777 Design Note.pdf" from oguchi-rd.com, which refuses scripts but may open in a browser |

## Photographs (freely licensed, for the launcher's cards)

| Machine | Note |
|---|---|
| MEGA65 | the one on Wikimedia Commons has a doubtful authorship claim; the C65's card stands in |
| Psion Workabout, Workabout mx, HC, MC 200, MC 400, MC Word | none on Wikimedia Commons; under "Not pictured" |
| Micro Craft Dimension 68000 | none looked for by the worker; under "Not pictured" |
| Corvus Concept | none found on Wikimedia Commons or Wikipedia; under "Not pictured" |
| Sage II | none on Wikimedia Commons (searched 2026-12-26); it is under "Not pictured" |
| Cerberus 2080 and 2100; Nuova Elettronica Z80NE | none on Wikimedia Commons (searched 2026-12-29); under "Not pictured" |
| Cromemco MCB-216, CB-308; TI-95 PROCALC | none on Wikimedia Commons; under "Not pictured" |

## Decisions that are the user's

- **Gigatron ROM v5a is not shipped**: the kit's own code is BSD-2-Clause, but the ROM also holds Microsoft's 6502
  BASIC, the Apple-1 monitor and pictures with their own terms. It is local firmware only unless overruled.
