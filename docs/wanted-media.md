# Wanted: firmware, media and documents we could not find

**Status:** a running list, kept by the main session. Add a line when a core's work stops for want of a file; take the
line out when the file is in `g:\downloads` (or `tests/data/local`) and the core uses it. Nothing here is ever
committed: all of it is local test material.

Everything goes into `g:\downloads`; say so in chat and it is picked up from there.

## Firmware (ROM dumps)

| Machine | What | Why |
|---|---|---|
| MEGA65 | the machine's own ROM (920xxx) | only the Open ROMs' font ships; the core starts with Open ROMs alone |
| HP-87 | its ROMs | not in MAME's sets; the HP-85 and HP-86B are built |
| HP 150 | its ROMs | not found |
| Thor (QL family) | its ROMs | not found |
| Philips P2000C | its ROM | not found |
| North Star Advantage | its ROM | not found |
| FM R-50 | its ROMs | not found |
| Atari ST Book | its ROM | not found |
| Microprofessor MPF-III | ROM dumps | not found |
| Epson QX-16 | the BIOS of the two-floppy model | not found |
| NEC PC-9821 | the first model's true ROM | the common copies are of later models |
| Sanyo MBC-555 | the keyboard's 8049 dump | the keyboard is modelled by behaviour |
| Torch Z80 card (BBC Micro) | `cccp094.rom`, the CCCP 0.94 ROM | only CCCP 1.02 was found |
| Telstar Arcade (Coleco), cartridges 1, 3 and 4 | the inner ROM (512 words of 13 bits) and PLA of the MPS 7600-002, -003 and -004 | the dies of -001 and -002 are photographed (Sean Riddle), but no reading was found. Without one only the 001's games can be played (`mps7600`) |
| Nintendo Color TV-Game 6, 15, Racing 112, Block Kuzushi, Computer TV Game | a die photograph or schematic of the Mitsubishi M58815P and M58816P and their successors; the Computer TV Game's ROM | only descriptions of the games were found |
| Bandai TV Jack 1000 to 5000, Epoch TV Game System 10 and TV Block | which chips they have, and anything about those that aren't General Instrument's | nothing was found |
| Lexicon LK-3000 | its cartridges (the programs are in them) | not in the sets we have, so there is no core yet |
| K-2-8 | the speech ROMs of its modules (`cm62214` to `cm62217`, `cm62219`) | the core takes them, but none has been tried |
| Cassette Vision (Epoch) | each cartridge's uPD777C or uPD778: its program (2K words of 12 bits) and its two pattern ROMs | no set in the archives we use; MAME names one, `cassvisn` |
| Picno, Picno 2 (Konami) | the H8/532's program: MAME's `hd6435328f10.u5` of the sets `picno` and `picno2`; anything about Konami's chip 054715 | the mask ROMs are at hand, the program isn't |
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
| HP-85, HP-86 | tape and disk images | the sites that hold them refuse scripts (series80.org, kaser.com) |
| SWTPC 6809 | a FLEX 9 system disk | the 6809 model waits for it |
| Commander X16 | `.crt` cartridges and games | the forum refuses scripts |
| Fujitsu FM-11 | disks | none found |
| PK8000 | a CP/M floppy | none found |
| NABU | cycles (programs from the network) | none found |
| Prológica CP-500 | disks | none found |
| Meritum | software | none found |
| NEC PC-8201, Olivetti M10 | programs | none found |
| Mindset | an MS-DOS disk of its own | none found |
| Video Genie III | disks | none found |
| DEC Rainbow | a whole CP/M-86/80 1.1 dump | the copies found are partial |
| Husky | software | none found |
| Sharp MZ-5500 | software | none found |
| Wren (Thorn EMI) | its eight disks, 200K images; above all `Operating_System.img` (SHA-1 `ae938464e9d9d790916212c603f2146b8310b3c7`) | MAME's `wren_flop` list names them, but no copy was found. With them the machine can be built: its ROM is here and MAME's driver works |
| Robotron A 7150 | the TOSEC disks | not in the copies we have |
| Sanyo MBC-555 | unprotected Mudpies and Major Motion | the dumps found are marked `[cp]`, have an empty boot sector and can't start |

The page https://bitsavers.org/bits/DIAB/ refuses scripts (403) but opens in a browser: anything there for the ABC 1600
(hard disk images above all) is welcome.

## Documents

| Machine | What |
|---|---|
| Franklin Ace 1000 | the technical manual |
| Sharp MZ-5500 | Sharp's technical manual |

## Photographs (freely licensed, for the launcher's cards)

| Machine | Note |
|---|---|
| MEGA65 | the one on Wikimedia Commons has a doubtful authorship claim; the C65's card stands in |
| Luxor ABC 1600 | none found; under "Not pictured" |
| Psion Workabout, Workabout mx, HC, MC 200, MC 400, MC Word | none on Wikimedia Commons; under "Not pictured" |
| Micro Craft Dimension 68000 | none looked for by the worker; under "Not pictured" |
| Corvus Concept | none found on Wikimedia Commons or Wikipedia; under "Not pictured" |
| Sage II | none on Wikimedia Commons (searched 2026-12-26); it is under "Not pictured" |
| Cromemco MCB-216, CB-308; TI-95 PROCALC | none on Wikimedia Commons; under "Not pictured" |

## Decisions that are the user's

- **Gigatron ROM v5a is not shipped**: the kit's own code is BSD-2-Clause, but the ROM also holds Microsoft's 6502
  BASIC, the Apple-1 monitor and pictures with their own terms. It is local firmware only unless overruled.
