<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Machines to do: the checklist

Every machine we know of that Vitrine hasn't got and nobody has been given, from the list of 2026-12-24
([remaining-machines.md](remaining-machines.md) has it as drawn up; [the plan](remaining-machines-plan.md) has what is scheduled).
Tick one when it is merged, and write "scheduled" beside it when it gets a group. What there is of firmware, software and documents
decides the order.

- **MAME's names** are of its ROM sets and software lists of 2026-12. What is there stays on the PC, never in the repository.
- **Ready**: ROMs, software and documents are all found. **Good, with a gap**: one of the three is partly missing. **Thin**: two are.
  **Blocked**: it can't do anything yet with what was found.

## The United Kingdom

Looked into on 2026-12-24: the ROM sets were opened, the software counted, and the pages visited, but where it says "not opened yet".

### Ready

| Done | Machine | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|
| [ ] | Psion Organiser II (CM, XP, LA, LZ, LZ64) and Organiser I | yes: about 40 versions in MAME's sets | yes: 121 packs for the II and 8 for the I (MAME `psion2`, `psion1`), more at [Jaap's page](https://www.jaapsch.net/psion/) | yes: technical reference manuals, datapack and file formats, at Jaap's page and [RetroIsle](https://www.retroisle.com/others/psion/organiser2/OriginalDocs/org2techmanual.php) | the HD6303 (`m6801`), the HD44780's kind of display |
| [ ] | Tatung Einstein 256 | yes: MOS 2.1 (`einst256`) | yes: the Einstein's own library, the 256's master disk and games pack ([tatungeinstein.co.uk](https://www.tatungeinstein.co.uk/front/imagefiles.htm)) | yes: owner's manual there; the V9938 is documented | the `einstein` core and the V9938: a new model |
| [ ] | Torch Z80 card for the BBC Micro (CPN; the Torch C-series is a BBC with it) | yes: CPN, CCCP and MCP versions ([mdfs.net](http://mdfs.net/System/ROMs/Torch/), `torchf`, `torchh`) | yes: 19 disks (MAME `bbc_flop_torch`), originals at [huininga.nl](https://acorn.huininga.nl/pub/disks/originals/Torch/) | yes: [system guide](https://www.chrisacorns.computinghistory.org.uk/docs/Torch/Torch_SystemGuide.pdf), programmers' and user guides | the `bbcmicro` core and the Z80: a second processor |
| [ ] | LSI Octopus | yes: main PROM and graphics card (`octopus`) | yes, few: Concurrent DOS 4.1 and 5.2, MS-DOS 2.11, diagnostics (MAME `octopus`) | yes: [technical manual](https://archive.decromancer.ca/bitsavers.org/pdf/lsiComputers/901133_LSI_Octopus_Technical_Manual_Dec84.pdf), 223 pages, and a system guide | the 8088, the Z80 and the PC's chips |
| [ ] | Husky Hunter, Hunter 2 and Hunter 16 | yes: many versions (`hunter`, `hunter2`, `hunter16`, `husky`; [GitHub](https://github.com/TheEPROM9/Husky-Computer-ROM-Images)) | some: 79 files of programs, demos and tools ([GitHub](https://github.com/TheEPROM9/Husky-Computer-Software)); CP/M programs load over the serial port | yes: [Hunter 2 manual](https://archive.org/details/husky-hunter-2-manual), [memory map and ports](https://seasip.info/VintagePC/husky2.html) | the Z80 (the NSC800 runs its code), CP/M |
| [ ] | Amstrad PcW16 | yes: the start-up ROM and system 1.12 (`pcw16`) | some: CP/M 2.2 and 3.1 disks and the system disk (MAME `pcw16`), a [BASIC](https://sourceforge.net/projects/pcw16basic/); no games found yet | yes: Anne's chip and Rosanne's calls ([RetroIsle](https://www.retroisle.com/amstrad/pcw/technical.php)) | the Z80 and a PC's floppy and serial chips; its Anne chip is new |

### Good, with a gap

| Done | Machine | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|
| [ ] | Psion Series 3, 3a, 3c, 3mx, Siena, Workabout, HC and MC | yes (`psion3` to `psionwamx`, `mc200`, `mc400`) | yes: 44 cards (MAME `psion_ssd`), and much shareware | yes: [SIBO C and hardware development kits](https://archive.org/details/psion-sibo-c-sdk) | the V30; Psion's own chips are new and are the work |
| [ ] | ICL One Per Desk (Merlin Tonto) | yes: complete, with Xchange and the telephone chip (`tonto`) | in its ROMs: Xchange and the telephone programs; no Microdrive cartridges found | part: a [museum write-up](https://binarydinosaurs.co.uk/Museum/icl/murraywriteup.php) and MAME's driver; no service manual found | the 68008, the QL's picture and Microdrives |
| [ ] | Acorn Cambridge Workstation (ABC 210) | yes (`acw443`) | some: Panos 1.4, BCPL, REDUCE (MAME `bbc_flop_32016`) | yes: [service manual](https://www.chrisacorns.computinghistory.org.uk/docs/Acorn/Manuals/Acorn_ACW_SM.pdf), Panos manuals | the `bbcmicro` core; needs a new processor, the 32016, which would also give the BBC that second processor |
| [ ] | Acorn Communicator | yes: English, Italian, Prestel and Spectar versions (`accomm`) | in its ROMs: View, ViewSheet, a terminal; no disks found | part: the [systems manual](https://computinghistory.org.uk/det/45230/Acorn-Communicator-Systems-Manual) is at the museum, no scan found | the 65816 and the Electron's picture chip |
| [ ] | Gemini Galaxy and MultiBoard | part: RP/M and board ROMs on enthusiasts' pages, not opened yet | yes: CP/M 2.2 and 9 disks shared with the Nascom (MAME `nascom_flop`) | yes: board manuals and 80-Bus News ([80bus.co.uk's copy](https://juergen-loh.github.io/80bus.co.uk/)) | the `nascom` core |
| [ ] | CST Thor 1, 20, 21 and XVI | yes, on [Dilwyn Jones's QL pages](https://dilwyn.theqlforum.com/qlrom/index.html), which refuse scripts: the user would download them | yes: most of the QL's | yes: [technical guide](https://sinclairql.net/downloads/1991_CST_Thor_Technical_Guide-THTG-SCN07-3578-0300dpi-col-SSLk-ReadIRIS-SQPP.pdf) | the `ql` core, the 68000 and 68020 |

### Thin

| Done | Machine | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|
| [ ] | Acorn Business Computers (ABC 100, 110, 300, 310) | yes (`abc110`, `abc310`) | little of their own; the BBC's 80186 disks are for another board | part: the ACW's manual covers the range | the `bbcmicro` core, Z80, 80286 |
| [ ] | Transam Tuscan | yes: monitor, BASIC 2.0 and CP/M BIOS ([owner's page](https://vintagecomputers.sdfeu.org/cpm/tuscan.htm)) | part: boot disks in the owner's Dropbox, not opened yet | no: hardware and software manuals only on the [museum's](https://computinghistory.org.uk/det/7015/Transam-Tuscan-S100-Hardware-Manual) shelf | the `triton` and S-100 work |

### Blocked

| Done | Machine | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|
| [ ] | Positron 9000 | yes: OS-9 in five ROMs (`positron`, [Binary Dinosaurs](https://binarydinosaurs.co.uk/Museum/Positron)) | none found; OS-9 programs might run | no: brochures and a review only | the 6809 |
| [ ] | Wren (Thorn EMI) | yes (`wren`) | none found: it stops at "Please insert your OPERATING SYSTEM DISK" | none found | the Z80 |
| [ ] | Tangerine Tiger (HH Tiger) | none public | an [owner](http://davidsonelectronics.co.uk/hh%20tiger.html) has imaged the disks, not published | none found | the Z80, 6809 and 7220 |

**Found on the way**, not on the first list: the Amstrad PDA600 (`pda600`, two cards) and the BBC Bridge Companion (`bridgec3`).
The Amstrad NC150 is written already, with the NC100.

**Skipped before, for want of ROMs:** Interak 1, PSI Comp 80.

## Everywhere else

Not looked into yet: only the names were looked up. **ROMs** means MAME has a set of the name, **software** a software list or a TOSEC
folder. Documents haven't been searched, and an empty line only means that the name wasn't there.

### New machines in the old style

| Done | Machine | ROMs | Software |
|---|---|---|---|
| [ ] | Agon Light |  | yes |
| [ ] | Cerberus 2080 and 2100 |  | yes |
| [ ] | Neo6502 |  | yes |
| [ ] | ZX Evolution (TS-Conf) | yes | yes |
| [ ] | Gigatron | yes |  |
| [ ] | RC2014 | yes |  |
| [ ] | Uzebox |  | yes |
| [ ] | MEGA65 (scheduled) |  | yes |
| [ ] | Foenix (C256, F256K) |  |  |
| [ ] | Aquarius+ |  |  |
| [ ] | ZX-Uno |  |  |
| [ ] | eLeMeNt ZX |  |  |
| [ ] | Zeal 8-bit |  |  |
| [ ] | X65 |  |  |
| [ ] | Colour Maximite |  |  |
| [ ] | Vampire V4 |  |  |

### USA and Canada: hobby and home

| Done | Machine | ROMs | Software |
|---|---|---|---|
| [ ] | MITS 680 | yes |  |
| [ ] | SWTPC 6800 and 6809 | yes |  |
| [ ] | Poly-88 and 8813 | yes |  |
| [ ] | North Star Horizon | yes | yes |
| [ ] | North Star Advantage |  | yes |
| [ ] | Vector Graphic | yes |  |
| [ ] | Cromemco |  | yes |
| [ ] | Geneve 9640 | yes |  |
| [ ] | Laser 3000 | yes | yes |
| [ ] | Franklin Ace | yes |  |
| [ ] | Unistar | yes |  |
| [ ] | Heathkit ET-3400 | yes |  |
| [ ] | MMD-1 | yes |  |
| [ ] | SuperPET | yes | yes |
| [ ] | MCM/70 | yes |  |
| [ ] | Sphere 1 |  |  |
| [ ] | TI-99/2 | yes |  |
| [ ] | H11 |  |  |
| [ ] | ICON |  |  |

### USA: business

| Done | Machine | ROMs | Software |
|---|---|---|---|
| [ ] | HP-85, 86 and 87 | yes | yes |
| [ ] | IBM 5100 | yes |  |
| [ ] | Tektronix 4051 | yes | yes |
| [ ] | DEC Rainbow | yes | yes |
| [ ] | DEC VT180 | yes | yes |
| [ ] | Tandy 2000 | yes | yes |
| [ ] | SuperBrain | yes | yes |
| [ ] | Xerox 820 | yes | yes |
| [ ] | Big Board | yes | yes |
| [ ] | Ampro | yes | yes |
| [ ] | Zorba | yes | yes |
| [ ] | Osborne Vixen | yes | yes |
| [ ] | Otrona Attache | yes | yes |
| [ ] | NCR Decision Mate V | yes | yes |
| [ ] | Dimension 68000 | yes | yes |
| [ ] | Sage II | yes | yes |
| [ ] | Canon Cat | yes |  |
| [ ] | Fortune 32:16 | yes |  |
| [ ] | Corvus Concept | yes |  |
| [ ] | GRiD Compass | yes |  |
| [ ] | Eagle | yes |  |
| [ ] | Visual 1050 (not on the first list) |  | yes |
| [ ] | HP 150 |  |  |
| [ ] | Professional 350 |  |  |
| [ ] | Morrow |  |  |

### Japan

| Done | Machine | ROMs | Software |
|---|---|---|---|
| [ ] | Sanyo MBC-200 | yes | yes |
| [ ] | Sanyo MBC-55x | yes | yes |
| [ ] | Fujitsu FM R |  | yes |
| [ ] | Nintendo Family BASIC |  | yes |
| [ ] | Casio FP-200 | yes |  |
| [ ] | Oki if800 | yes |  |
| [ ] | NEC TK-80 and TK-80BS | yes |  |
| [ ] | NEC PC-8500 | yes |  |
| [ ] | Fujitsu FM-16 beta | yes |  |
| [ ] | Sharp MZ-3500 | yes |  |
| [ ] | Sharp MZ-5500 | yes |  |
| [ ] | Sharp MZ-6500 | yes |  |
| [ ] | Mitsubishi Multi 16 | yes |  |
| [ ] | Hitachi B16 | yes |  |
| [ ] | Canon AS-100 and BX-1 |  |  |
| [ ] | LKIT-16 |  |  |
| [ ] | Sharp MZ-2800 |  |  |
| [ ] | Sord M23, M68 and M100 |  |  |
| [ ] | National JR-300, JR-800 and Mybrain |  |  |

### Germany, France, Benelux, Italy

| Done | Machine | ROMs | Software |
|---|---|---|---|
| [ ] | Kramer MC | yes | yes |
| [ ] | Squale | yes | yes |
| [ ] | Z80NE (not on the first list) |  | yes |
| [ ] | Robotron A 7150 | yes | yes |
| [ ] | MC 80 | yes |  |
| [ ] | Triumph-Adler P2 and P3 | yes |  |
| [ ] | Olympia Boss | yes |  |
| [ ] | Olympia People |  | yes |
| [ ] | Tulip System I | yes |  |
| [ ] | Goupil G1 and G2 | yes |  |
| [ ] | Micral | yes |  |
| [ ] | Thomson TO16 | yes |  |
| [ ] | Prodest PC128S |  | yes |
| [ ] | VCS-80 | yes |  |
| [ ] | Elektor SC/MP | yes |  |
| [ ] | Homebuilt Z80 | yes |  |
| [ ] | Robotron PC 1715 |  |  |
| [ ] | NDR-Klein-Computer |  |  |
| [ ] | Genie III |  |  |
| [ ] | Philips P2000C |  |  |
| [ ] | Holborn 6100 |  |  |
| [ ] | Goupil G3 |  |  |

### Nordic

| Done | Machine | ROMs | Software |
|---|---|---|---|
| [ ] | Luxor ABC 1600 | yes | yes |
| [ ] | RC702 Piccolo | yes | yes |
| [ ] | RC759 Piccoline | yes |  |
| [ ] | Facit DTC | yes |  |
| [ ] | Mycron |  |  |

### Eastern Europe

| Done | Machine | ROMs | Software |
|---|---|---|---|
| [ ] | Iskra Delta Partner | yes |  |
| [ ] | Pyldin 601 | yes | yes |
| [ ] | SAPI-1 | yes |  |
| [ ] | PP 01 | yes |  |
| [ ] | Cvicny | yes |  |
| [ ] | HC-85 to HC-91 | yes |  |
| [ ] | TIM-011 | yes |  |
| [ ] | TIM-100 | yes |  |
| [ ] | Lola 8 | yes |  |
| [ ] | Mazovia |  |  |
| [ ] | Bosman 8 |  |  |
| [ ] | aMIC |  |  |
| [ ] | PRAE |  |  |
| [ ] | TIM-S |  |  |
| [ ] | Microkey |  |  |

### USSR

| Done | Machine | ROMs | Software |
|---|---|---|---|
| [ ] | Poisk | yes | yes |
| [ ] | Elektronika MS 1502 | yes | yes |
| [ ] | ES-1840 to 1849 | yes | yes |
| [ ] | Okean-240 | yes |  |
| [ ] | Iskra 1030 | yes |  |
| [ ] | Unior | yes |  |
| [ ] | SM-1800 | yes |  |
| [ ] | MK-85 | yes |  |
| [ ] | MK-90 | yes |  |
| [ ] | Krista | yes |  |
| [ ] | KAY | yes |  |
| [ ] | Profi | yes |  |
| [ ] | Iskra-226 |  |  |
| [ ] | Elektronika 85 |  |  |
| [ ] | Leningrad |  |  |
| [ ] | Byte |  |  |
| [ ] | Dubna 48K |  |  |

### Asia, Australia, Brazil

| Done | Machine | ROMs | Software |
|---|---|---|---|
| [ ] | Bondwell 2, 12 and 14 | yes | yes |
| [ ] | Bit 90 | yes | yes |
| [ ] | VTech Socrates | yes | yes |
| [ ] | DREAM 6800 | yes | yes |
| [ ] | Itautec I-7000 | yes | yes |
| [ ] | CEC-I | yes | yes |
| [ ] | Goldstar FC-100 | yes |  |
| [ ] | Dulmont Magnum | yes |  |
| [ ] | Microdigital TK range | yes |  |
| [ ] | Unitron | yes |  |
| [ ] | Dynacom and Microdigital Apple II clones | yes |  |
| [ ] | MPF-III |  |  |
| [ ] | Goldstar FC-80 and FC-150 |  |  |
| [ ] | CP-200 |  |  |
| [ ] | Dismac D8000 |  |  |

### More models of what we have

| Done | Machine | ROMs | Software |
|---|---|---|---|
| [ ] | CBM 8296 | yes | yes |
| [ ] | PC-9821s | yes | yes |
| [ ] | Mac Portable | yes | yes |
| [ ] | PowerBook 100 | yes | yes |
| [ ] | 68040 Macs | yes | yes |
| [ ] | Amiga 4000T | yes | yes |
| [ ] | More makers' MSX machines | yes | yes |
| [ ] | Timex TC3256 |  |  |
| [ ] | CPC 472 |  |  |
| [ ] | Atari ST Book |  |  |
| [ ] | QX-16 |  |  |

### Pocket computers

| Done | Machine | ROMs | Software |
|---|---|---|---|
| [ ] | TI-74 | yes | yes |
| [ ] | TI CC-40 | yes | yes |
| [ ] | Sharp PC-1500 | yes |  |
| [ ] | Casio PB-100 |  | yes |
| [ ] | Sharp PC-1211 |  |  |
| [ ] | Casio PB-700 and FX-702P |  |  |
| [ ] | HP-71B and HP-75 |  |  |

### Workstations and PDAs

| Done | Machine | ROMs | Software |
|---|---|---|---|
| [ ] | NeXT | yes | yes |
| [ ] | HP 9000/300 | yes | yes |
| [ ] | Sun 2 and 3 | yes |  |
| [ ] | Apollo | yes | yes |
| [ ] | AT&T UNIX PC | yes |  |
| [ ] | SGI Indy | yes |  |
| [ ] | PERQ | yes |  |
| [ ] | Xerox Alto | yes |  |
| [ ] | BeBox | yes |  |
| [ ] | Commodore 900 | yes |  |
| [ ] | Newton | yes |  |
| [ ] | Xerox Star |  | yes |
| [ ] | Psion Series 5, Revo and Series 7 | yes | yes |

### Skipped before

No usable ROMs were found for the ComPAN 8, Baby 2650, Sony SMC-70 and Casio FP-1000, and no software for the NEC PC-100, MUPID II,
Irisha and PEL Galeb.
