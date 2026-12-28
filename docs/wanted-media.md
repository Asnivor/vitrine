# Wanted: firmware, media and documents we could not find

**Status:** a running list, kept by the main session. Add a line when a core's work stops for want of a file; take the
line out when the file is in `g:\downloads` (or `tests/data/local`) and the core uses it. Nothing here is ever
committed: all of it is local test material.

Everything goes into `g:\downloads`; say so in chat and it is picked up from there.

MAME's lists mark a program `supported="no"` when MAME can't run it. That doesn't mean that it wasn't dumped: look for the
SHA-1.

## Firmware (ROM dumps)

| Machine | What | Why |
|---|---|---|
| HP-87 | its system ROMs | not in MAME's sets; twenty option ROMs of the HP-85 and HP-87 are here (28 December 2026); the HP-85 and HP-86B are built |
| North Star Advantage | the keyboard and drive controller's program, `advantage_8035_rom.bin` (`e2ba0f7d426bf4441c2dc19a3d5dbc52c2834ea4`) | the boot ROMs, revisions A and B, are here with a disassembly (github.com/k0x2e/nsci-advantageroms, 181161d), so the machine can be built without it |
| FM R-50 | its ROMs | not found |
| Atari ST Book | its own TOS: 256K, version 2.08 (or 2.06 of an early machine) | never dumped, says MAME; the ordinary TOS 2.06 isn't it. Its start-up code, ROM disk and registers are listed at github.com/sarnau/AtariSTRomListings, without GEMDOS, VDI, AES and desktop |
| Konami Picno, Picno 2 | `hd6435328f10.u5`, 32K (`d4ab3e932fd513f0ef9d9f03097e59a8d3baffdc`, and `9aa7672738f6b7d82557792ce12cd70335278673` for the Picno 2) | dumped, but every copy of the sets found lacks it |
| Epson QX-16 | the BIOS of the two-floppy model | not found; the copies in circulation (`bios2.26h.bin`) are the hard disk model's, which is here |
| NEC PC-9821 | the first model's true ROM (1992, 80386SX) | the copies in circulation, MAME's `pc9821` among them, are of an altered PC-9801BX4 |
| Sanyo MBC-555 | the keyboard's 8049 dump | a mask ROM that nobody has dumped well; the keyboard is modelled by behaviour, and works |
| Torch Z80 card (BBC Micro) | `cccp094.rom`, the CCCP 0.94 ROM | only CCCP 1.02 was found, and the card works with it; mdfs.net/System/ROMs/Torch lists 0.94 but the file is gone |

## Media (disks, tapes, cartridges, programs)

| Machine | What | Why |
|---|---|---|
| HP-85, HP-86 | more tape and disk images | series80.org's programs are here, from the Internet Archive (28 December 2026): two whole packs and some 350 single programs; kaser.com refuses scripts |
| SWTPC 6809 | a FLEX 9 system disk | the 6809 model waits for it |
| Commander X16 | `.crt` cartridges and games | the forum refuses scripts |
| Fujitsu FM-11 | disks | none found |
| PK8000 | a CP/M floppy | none found |
| NABU | cycles (programs from the network) | none found |
| Prológica CP-500 | disks | none found |
| Meritum | software | none found |
| Olivetti M10 | programs | none found |
| Mindset | an MS-DOS disk of its own | none found |
| Video Genie III | disks: MAME's list `genie3_flop` has twelve | no copy found |
| DEC Rainbow | a whole CP/M-86/80 1.1 dump | MAME's `cpm8011` lacks sector 5 of tracks 1 and 2, like the other copies |
| Husky | software | none found |
| Sharp MZ-5500 | MAME's list `mz5500_flop`: CP/M-86 and four MS-DOS disks | no copy found |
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
