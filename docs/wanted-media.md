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
| MEGA65 | the machine's own ROM (920xxx) | only the Open ROMs' font ships; the core starts with Open ROMs alone |
| HP-87 | its ROMs | not in MAME's sets; the HP-85 and HP-86B are built |
| HP 150 | MAME's set `hp150`: `1818-3328.u513` (SHA-1 `75d0f282d5776486d9e33af9485611f76aab9f62`) | dumped, but no copy found |
| Thor (QL family) | its ROMs | not found |
| Philips P2000C | its ROM | not found |
| North Star Advantage | MAME's set `nsadvant`: `advantage_boot_prom.bin` (`11b5fc73b4135963c495ba9500d7eb736ab0c8a2`), `advantage_8035_rom.bin` (`e2ba0f7d426bf4441c2dc19a3d5dbc52c2834ea4`) | dumped, but no copy found |
| FM R-50 | its ROMs | not found |
| Atari ST Book | its ROM | not found |
| Microprofessor MPF-III | MAME's set `mpf3` | dumped, but no copy found |
| Konami Picno, Picno 2 | `hd6435328f10.u5`, 32K (`d4ab3e932fd513f0ef9d9f03097e59a8d3baffdc`, and `9aa7672738f6b7d82557792ce12cd70335278673` for the Picno 2) | dumped, but every copy of the sets found lacks it |
| Epoch Cassette Vision | MAME's list `cassvisn_cart`, 11 cartridges with a program and patterns each; the first, `d777c005prog.s01`, is 0F00h bytes (`b26baf2fd9b961b5a0e0475dfac93c18bd54cc4d`) | dumped, but no copy found |
| Epson QX-16 | the BIOS of the two-floppy model | not found |
| NEC PC-9821 | the first model's true ROM | the common copies are of later models |
| Sanyo MBC-555 | the keyboard's 8049 dump | the keyboard is modelled by behaviour |
| Torch Z80 card (BBC Micro) | `cccp094.rom`, the CCCP 0.94 ROM | only CCCP 1.02 was found |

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
| Olivetti M10 | programs | none found; the PC-8201's are in MAME's list `pc8201`, not tried yet |
| Mindset | an MS-DOS disk of its own | none found |
| Video Genie III | disks: MAME's list `genie3_flop` has twelve | no copy found |
| DEC Rainbow | a whole CP/M-86/80 1.1 dump | MAME's list `rainbow` has one (`cpm8011`), not tried yet |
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
