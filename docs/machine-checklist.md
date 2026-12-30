<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Machines to do: the checklist

Every machine we know of that Vitrine hasn't got and nobody has been given, from the list of 2026-12-24
([remaining-machines.md](remaining-machines.md) has the parts missing from existing cores; [the plan](remaining-machines-plan.md) has what is scheduled).
Tick one when it is merged, and write "scheduled" beside it when it gets a group. What there is of firmware, software and documents
decides the order.

- **What is still to do** is in the issue tracker, under [`new machine`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+is%3Aopen+label%3A%22new+machine%22), a machine an issue. This page keeps what was found out about each.
- **MAME's names** are of its ROM sets and software lists of 2026-12. What is there stays on the PC, never in the repository.
- **Ready**: ROMs, software and documents are all found, or what is missing hardly matters. **Good, with a gap**: one of the three is partly missing. **Thin**: two are.
  **Blocked**: it can't do anything yet with what was found.

## The United Kingdom

Looked into on 2026-12-24: the ROM sets were opened, the software counted, and the pages visited, but where it says "not opened yet".

### Ready

| Done | Machine | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|
| [x] | Psion Organiser II (CM, XP, LA, LZ, LZ64) and Organiser I | yes: about 40 versions in MAME's sets | yes: 121 packs for the II and 8 for the I (MAME `psion2`, `psion1`), more at [Jaap's page](https://www.jaapsch.net/psion/) | yes: technical reference manuals, datapack and file formats, at Jaap's page and [RetroIsle](https://www.retroisle.com/others/psion/organiser2/OriginalDocs/org2techmanual.php) | the HD6303 (`m6801`), the HD44780's kind of display |
| [x] | Tatung Einstein 256 | yes: MOS 2.1 (`einst256`) | yes: the Einstein's own library, the 256's master disk and games pack ([tatungeinstein.co.uk](https://www.tatungeinstein.co.uk/front/imagefiles.htm)) | yes: owner's manual there; the V9938 is documented | the `einstein` core and the V9938: a new model |
| [x] | Torch Z80 card for the BBC Micro (CPN; the Torch C-series is a BBC with it) | yes: CPN, CCCP and MCP versions ([mdfs.net](http://mdfs.net/System/ROMs/Torch/), `torchf`, `torchh`) | yes: 19 disks (MAME `bbc_flop_torch`), originals at [huininga.nl](https://acorn.huininga.nl/pub/disks/originals/Torch/) | yes: [system guide](https://www.chrisacorns.computinghistory.org.uk/docs/Torch/Torch_SystemGuide.pdf), programmers' and user guides | the `bbcmicro` core and the Z80: a second processor |
| [x] | LSI Octopus | yes: main PROM and graphics card (`octopus`) | yes, few: Concurrent DOS 4.1 and 5.2, MS-DOS 2.11, diagnostics (MAME `octopus`) | yes: [technical manual](https://archive.decromancer.ca/bitsavers.org/pdf/lsiComputers/901133_LSI_Octopus_Technical_Manual_Dec84.pdf), 223 pages, and a system guide | `octopus` core, 2026-12-25 |
| [x] | Husky Hunter and Hunter 2 (the Hunter 16 is left out: it wants a V25) | yes: many versions (`hunter`, `hunter2`, `hunter16`, `husky`; [GitHub](https://github.com/TheEPROM9/Husky-Computer-ROM-Images)) | some: 79 files of programs, demos and tools ([GitHub](https://github.com/TheEPROM9/Husky-Computer-Software)); CP/M programs load over the serial port | yes: [Hunter 2 manual](https://archive.org/details/husky-hunter-2-manual), [memory map and ports](https://seasip.info/VintagePC/husky2.html) | the Z80 (the NSC800 runs its code), CP/M |
| [x] | Amstrad PcW16 | yes: the start-up ROM and system 1.12 (`pcw16`) | some: CP/M 2.2 and 3.1 disks and the system disk (MAME `pcw16`), a [BASIC](https://sourceforge.net/projects/pcw16basic/) that is a compiler for Windows; no games found yet | yes: Anne's chip and Rosanne's calls ([RetroIsle](https://www.retroisle.com/amstrad/pcw/technical.php)) | the Z80 and a PC's floppy and serial chips; its Anne chip is new |

### Good, with a gap

| Done | Machine | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|
| [x] | [Psion Series 3, 3a, 3c, 3mx, Siena, Workabout, HC and MC](psion3.md) | yes (`psion3` to `psionwamx`, `mc200`, `mc400`) | yes: 44 cards (MAME `psion_ssd`), and much shareware | yes: [SIBO C and hardware development kits](https://archive.org/details/psion-sibo-c-sdk) | the V30; Psion's own chips are new and are the work |
| [ ] | ICL One Per Desk (Merlin Tonto) | yes: complete, with Xchange and the telephone chip (`tonto`) | in its ROMs: Xchange and the telephone programs; no Microdrive cartridges found | part: a [museum write-up](https://binarydinosaurs.co.uk/Museum/icl/murraywriteup.php) and MAME's driver; no service manual found; its variant of the QL's driver is thin and doesn't work (no dumps of the 8051 or the speech chip), so it was set aside on 27 December 2026 | the 68008, the QL's picture and Microdrives |
| [ ] | Acorn Cambridge Workstation (ABC 210) | yes (`acw443`) | some: Panos 1.4, BCPL, REDUCE (MAME `bbc_flop_32016`) | yes: [service manual](https://www.chrisacorns.computinghistory.org.uk/docs/Acorn/Manuals/Acorn_ACW_SM.pdf), Panos manuals | the `bbcmicro` core; needs a new processor, the 32016, which would also give the BBC that second processor |
| [ ] | Acorn Communicator | yes: English, Italian, Prestel and Spectar versions (`accomm`) | in its ROMs: View, ViewSheet, a terminal; no disks found | part: the [systems manual](https://computinghistory.org.uk/det/45230/Acorn-Communicator-Systems-Manual) is at the museum, no scan found | the 65816 and the Electron's picture chip |
| [ ] | Gemini Galaxy and MultiBoard | part: RP/M and board ROMs on enthusiasts' pages, not opened yet | yes: CP/M 2.2 and 9 disks shared with the Nascom (MAME `nascom_flop`) | yes: board manuals and 80-Bus News ([80bus.co.uk's copy](https://juergen-loh.github.io/80bus.co.uk/)) | the `nascom` core |
| [ ] | CST Thor 1 (8): **ready**, a model of `ql` ([ql.md](ql.md)); 20, 21 and XVI open | yes, local (28 December 2026), from [Dilwyn Jones's QL pages](https://sinclairql.net/djw/qlrom/index.html): Thor 8 4.10 to 4.22, Thor 20 and 21 5.22, Thor XVI 6.30 to 6.41 | yes: most of the QL's | yes: [technical guide](https://sinclairql.net/downloads/1991_CST_Thor_Technical_Guide-THTG-SCN07-3578-0300dpi-col-SSLk-ReadIRIS-SQPP.pdf) | the `ql` core, the 68000 and 68020 |

### Thin

| Done | Machine | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|
| [ ] | Acorn Business Computers (ABC 100, 110, 300, 310) | yes (`abc110`, `abc310`) | little of their own; the BBC's 80186 disks are for another board | part: the ACW's manual covers the range | the `bbcmicro` core, Z80, 80286 |
| [ ] | Transam Tuscan | yes: monitor, BASIC 2.0 and CP/M BIOS ([owner's page](https://vintagecomputers.sdfeu.org/cpm/tuscan.htm)) | part: boot disks in the owner's Dropbox, not opened yet | no: hardware and software manuals only on the [museum's](https://computinghistory.org.uk/det/7015/Transam-Tuscan-S100-Hardware-Manual) shelf | the `triton` and S-100 work |

### Blocked

| Done | Machine | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|
| [ ] | Positron 9000 | yes: OS-9 in five ROMs (`positron`, [Binary Dinosaurs](https://binarydinosaurs.co.uk/Museum/Positron)) | none found; OS-9 programs might run | no: brochures and a review only | the 6809 |
| [x] | Wren (Thorn EMI) | **ready**: yes (`wren`) | yes: all eight disks, from [mdfs.net](https://mdfs.net/Mirror/Image/WrenCPM/), as MAME lists them, and BBC BASIC | MAME's driver, which works since November 2025 | the Z80 |
| [ ] | Tangerine Tiger (HH Tiger) | none public | an [owner](http://davidsonelectronics.co.uk/hh%20tiger.html) has imaged the disks, not published | none found | the Z80, 6809 and 7220 |

**Found on the way**, not on the first list: the Amstrad PDA600 (`pda600`, two cards) and the BBC Bridge Companion (`bridgec3`).
The Amstrad NC150 is written already, with the NC100.

**Skipped before, for want of ROMs:** Interak 1, PSI Comp 80.

## Everywhere else

Looked into on 2026-12-24, less closely than the United Kingdom's: the ROMs by MAME 0.289's own word for them (works, imperfect,
preliminary, a skeleton, undumped parts), the software counted in MAME's lists, TOSEC and Bitsavers, and one or two web searches for each
of the less known. Most pages were seen in the search's results and not read, and nothing has been run. "Not found" is not "doesn't
exist". A file count is of files, and versions of the same program count more than once.

### The order to take them in

By what was found, and by what one piece of work can share. Each line is about one worker's group.

| Group | Machines | Why here |
|---|---|---|
| 1. Apple II relatives | Franklin Ace, Unitron, Dynacom, CEC-I, Microdigital's TK3000, MPF-III | new models of a core we have, with the Apple's software |
| 2. Spectrum relatives | HC-85 to HC-91, TK90X and TK95, Leningrad, Byte, Profi, KAY, TS-Conf | the same, with the Spectrum's |
| 3. One new model each | CBM 8296 and SuperPET, PC128S, Facit DTC, Genie III, QX-16, Aquarius+, Bit 90, TK85 | all done (the Genie III on 28 December 2026) |
| 4. Later Macs and PC-98s | 68040 Macs, Portable, PowerBook 100; PC-9821s | large libraries on cores we have |
| 5. PC relatives (done) | Poisk, MS 1502, ES-184x, Iskra 1030, TO16; Rainbow, MBC-55x | the PC's parts, and two well-kept American machines |
| 6. Other 8086 machines | MZ-5500 and 6500, A 7150, RC759, Tandy 2000, Decision Mate V | the 8086, 80186 and uPD7220 |
| 7. CP/M machines (done) | Xerox 820 and Big Board, Vixen, Zorba, Attache, Visual 1050, Bondwells, RC702, Partner, Ampro | one set of Z80 parts; most need no terminal |
| 8. 6800 machines (done but for the SWTPC 6809, whose FLEX 9 system disk was found on 28 December 2026 at deramp.com, and the Squale, which has two cartridges and no disks to hand) | SWTPC, MITS 680, DREAM 6800, ET-3400, Pyldin 601, Squale | the 6800 and 6809; brings the serial terminal that the boards want as well |
| 9. S-100 machines | North Star Horizon, Poly-88 and 8813, Vector Graphic, Cromemco | the Altair's core, and the terminal of group 8 |
| 10. New machines | Agon Light, Neo6502, Cerberus, Gigatron, Uzebox | free firmware that may ship, and living software |
| 11. Geneve 9640 | alone | the best of the TI-99's line |
| 12. Pocket computers | CC-40 and TI-74, PC-1500, MK-85 and MK-90 | small; one new processor |
| 13. HP-85 and 86 | alone | HP's own processor; everything about it was kept |
| 14. 68000 machines | Sage II, Dimension 68000, Corvus Concept, ABC 1600 | the 68000 |
| Later, one worker each | NeXT, HP 9000/300, Sun, Apollo, UNIX PC, Tektronix 4051, Family BASIC, Alto, Star, PERQ, Indy, BeBox | everything was found, but each is big |

### New machines in the old style

| Done | Machine | Verdict | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|---|
| [x] | Agon Light | done 2026-12-27, see [agon.md](agon.md) | yes: MOS and VDP, MIT ([agon-mos](https://github.com/AgonPlatform/agon-mos)), may ship | yes: 33 TOSEC files and [games on GitHub](https://github.com/LuzrBum/Agon-Games) | yes: [the platform's own](https://agonconsole8.github.io/agon-docs/) | the Z80; the eZ80 and the ESP32's picture and sound are new |
| [x] | Neo6502 | done 2026-12-27, see [neo6502.md](neo6502.md) | yes: MIT ([neo6502-firmware](https://github.com/paulscottrobson/neo6502-firmware)), may ship | yes: 182 TOSEC files, games with the firmware | yes: with the firmware | the 65C02; the rest is its firmware's calls |
| [x] | Cerberus 2080 and 2100 | done 2026-12-29, see [cerberus.md](cerberus.md) | yes: the maker's card files and BBC BASIC, MIT and zlib, may ship | yes: the maker's card and 16 TOSEC files | yes: manual from Olimex | the Z80 and the 65C02; CAT written again, the CPLDs' picture, the mailboxes |
| [x] | Magnavox Odyssey, ITT Odyssee, Overkal ([odyssey.md](odyssey.md)) | **ready** | none | jumper cards | Magnavox 6500 service sheets | analogue calibration and clone wiring |
| [x] | Gigatron (done: the `gigatron` core, [gigatron.md](gigatron.md)) | **ready** | yes: BSD-2 ([gigatron-rom](https://github.com/kervinck/gigatron-rom)), may ship; `gigatron` works | yes: applications with the ROM | yes: schematics and the instruction set as code | nothing, but it is small: a TTL processor |
| [x] | Pong consoles (done: the `pong` core, [pong.md](pong.md)) | **ready** | none needed: the games are in the chip | none: the games are built in | yes: General Instrument's 1978 data book and the AY-3-8515's page | the AY-3-8500 and AY-3-8550 as new shared devices (`devices/games/ay38500`) |
| [x] | [PC Engine and TurboGrafx-16](pcengine.md) | HuCards and CDs | System Card for CD | 423 Japanese and US images, 5 SuperGrafx, 6 CDs | Hudson manuals | Memory Base 128 and timing checks pending |
| [x] | [Sony PlayStation and PS one](psx.md) | CDs and programs | 512 KiB BIOS per model | 30 local discs and hardware test programs | psx-spx | Timing, peripheral and sound checks pending |
| [x] | [Uzebox](uzebox.md) | **ready** | none needed: a game is the program | yes: 105 (MAME `uzebox`) | yes: wiki and free source | nothing: the AVR is new |
| [x] | Watara Supervision (done: the `svision` core, [svision.md](svision.md)) | **ready** | none needed: the cartridges are the programs | yes: 68 cartridges (MAME `svision`) | yes: MAME's driver and Potator | the 65C02 |
| [x] | Gamate (done: the `gamate` core, [gamate.md](gamate.md)) | **ready** | yes, works (`gamate`, UMC and BIT) | yes: 61 cards (MAME `gamate`) | yes: Kevtris's *Gamate Inside* notes and MAME's driver | the 6502; a new video chip and AY sound layout |
| [x] | ZX Evolution (TS-Conf) | **ready** | yes (`pentevo`, `tsconf`) | yes: demos and games on its site; MAME's list not counted | yes: [TS-Conf's papers](https://prods.tslabs.info/), manual on archive.org | `tsconf` core, 2026-12-25 |
| [x] | RC2014 (done: the `rc2014` core, [rc2014.md](rc2014.md)) | **ready** | yes: nine sets work; RomWBW is AGPL-3 | yes: any CP/M program | yes: modules' schematics | the Z80, SIO, CP/M; it needs a serial terminal |
| [x] | Aquarius+ | **ready** | yes: MIT, may ship; `aquariusp` works | yes: with its firmware, and the Aquarius's 63 | yes: [wiki](https://github.com/fvdhoef/aquarius-plus/wiki) | done: the `aquariusplus` core ([aquariusplus.md](aquariusplus.md)) |
| [ ] | MEGA65 (the `mega65` core is written, [mega65.md](mega65.md)) | **waits for its ROM** | only the Open ROMs are here; the machine's own ROM (BASIC 65), which its programs want, is behind a login | yes: 25 TOSEC files | yes | the `c65` core |
| [ ] | Foenix (C256, F256K) | good, with a gap | kernel on GitHub, no licence stated | some: on GitHub, not counted | yes: the F256 manual, CC-BY-SA | the 65C02; the 65816 from the IIGS |
| [ ] | X65 | good, with a gap | yes: BSD-3 firmware | few | yes: x65.zone | the 65816 |
| [ ] | Zeal 8-bit | good, with a gap | yes: Apache-2.0, may ship | few | yes: docs.zeal8bit.com | the Z80 |
| [ ] | ZX-Uno | good, with a gap | yes, but no licence stated | yes: the Spectrum's | yes: a guide | the `zxspectrum` core |
| [ ] | eLeMeNt ZX | thin | not found | yes: the Spectrum's | not found | the `zxspectrum` core |
| [ ] | Colour Maximite | thin | MMBasic 3 and later isn't free | some: BASIC listings | yes: geoffg.net | nothing: it would be a MMBasic interpreter |
| [ ] | Vampire V4 | blocked | its core is closed | yes: the Amiga's | part | the `amiga` core; the 68080 is undocumented in detail |

### USA and Canada: hobby and home

| Done | Machine | Verdict | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|---|
| [x] | SWTPC 6800 and 6809 (SWTBUG, MIKBUG and S-BUG: the `swtpc` core, [swtpc.md](swtpc.md)) | **ready** | yes: seven sets work (`swtpc`, `swtpc09`...) | yes: FLEX 1, 2 and 3 disks ([deramp.com](https://deramp.com/swtpc.com/)) | yes: 62 on Bitsavers, 17 on archive.org | the `swtpc` core ([swtpc.md](swtpc.md)), with FLEX 9 on the 6809 since 28 December 2026 |
| [x] | North Star Horizon (done: the `horizon` core, [horizon.md](horizon.md); double density systems only) | **ready** | yes: it starts from its disk card's PROM (`s100_nsmdsad`); only an optional one of its own is undumped (`nshrz`) | yes: 260 disks (MAME `horizon`), 87 TOSEC files | yes: 13 on Bitsavers | the Altair's S-100 parts; needs a terminal |
| [x] | Poly-88 and 8813 (done: the `poly88` core, [poly88.md](poly88.md)) | **ready** | yes: both work (`poly88`, `poly8813`) | yes: tapes, disks and CP/M ([deramp.com](https://deramp.com/polymorphic-computers/)) | yes: 11 on Bitsavers | the 8080 and the Altair's S-100 parts |
| [x] | Geneve 9640 | **done** ([geneve.md](geneve.md)) | yes (`geneve`, `genmod`) | yes: MDOS ([Ninerpedia](https://ninerpedia.org/wiki/GeneveOS)) and most TI-99 programs | yes: Ninerpedia and the MDOS manual | the TI-99's parts, the TMS9995 and the V9938 |
| [x] | Franklin Ace | **ready** | yes: four work (`ace100` to `ace2200`) | yes: the Apple II's | yes: [the 1000's technical manual](https://osiweb.org/other/franklin-ace1000.pdf) | done: the `apple2` core ([apple2.md](apple2.md)) |
| [x] | SuperPET | **ready** | yes (`superpet`) | yes: 21 disks (MAME `superpet`), OS-9 | yes: schematics, reference and [disassemblies](https://mikenaberezny.com/hardware/superpet/) | the `pet` core and the 6809 |
| [x] | MITS 680 | **ready** | yes (`mits680b`) | some: BASIC, assembler, monitor ([deramp.com](https://deramp.com/downloads/altair/software/altair_680/)) | yes: there | done: the `altair680` core ([altair680.md](altair680.md)) |
| [x] | North Star Advantage | **ready**: yes (`advantage`) | yes, local: boot ROMs A and B; the 8035's was never dumped, and a stand-in of ours does its work | yes: 15 disks (MAME `advantage`), 15 TOSEC files | yes: technical manual | the Z80; its own picture |
| [ ] | Vector Graphic | good, with a gap | yes (`vector1`, `vector3`, `vector4`) | part: disk images on Bitsavers (7 files), not opened | yes: 83 on Bitsavers | the S-100 parts |
| [ ] | Cromemco (the Single Card Computers are done: the `cromemco` core, [cromemco.md](cromemco.md); the System machines that the disks want are open) | good, with a gap | yes: `mcb216`, `cb308`, `c10` | yes: 39 TOSEC files, for the bigger System machines | yes: 44 on Bitsavers, over 100 on archive.org | the S-100 parts; no ROM set for the machines the disks need |
| [x] | Heathkit ET-3400 (done: the `et3400` core, [et3400.md](et3400.md); the ETA-3400 accessory is not there) | good, with a gap | yes, works (`et3400`) | typed from its course books | yes: manuals on archive.org | the 6800 |
| [ ] | MMD-1 | good, with a gap | yes, works (`mmd1`, `mmd2`) | typed from the Bugbooks | yes: 4 on Bitsavers | the 8080 |
| [ ] | MCM/70 | good, with a gap | yes, preliminary (`mcm70`) | three tapes ([York University](https://museum.eecs.yorku.ca/)) | yes: manuals and a free emulator's guide | nothing: the 8008 is new; APL |
| [ ] | Sphere 1 | good, with a gap | not in MAME; its emulator's site has them | some: BASIC and tapes ([sphere.computer](https://sphere.computer/)) | yes: 34 on Bitsavers with schematics | the 6800 |
| [ ] | Laser 3000 | good, with a gap | one ROM of the set undumped (`laser3k`) | two of its own; it runs part of the Apple II's | part: user's and BASIC manuals | the `apple2` core |
| [x] | TI-99/2 | **done** ([ti992.md](ti992.md)) | yes (`ti99_224`, `ti99_232`) | none found: it never went on sale | yes: [documents](http://www.99er.net/992.html) | the TI-99's TMS9995 |
| [ ] | H11 | thin | none needed, or DEC's | HT-11 and RT-11 | yes: on Bitsavers | the PDP-11 processor; needs a terminal |
| [ ] | Unistar | blocked | yes (`unistar`) | none: it is a terminal | user's manual only | nothing |
| [ ] | ICON | blocked | not found | not found | part | the 80186 |

### USA: business

| Done | Machine | Verdict | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|---|
| [x] | DEC Rainbow | **ready** | yes, imperfect in MAME (`rainbow`) | yes: 18 disks (MAME) and 19 TOSEC files, Windows 1.03 among them | yes: 44 on Bitsavers, the technical set with them | done: the `rainbow` core ([rainbow.md](rainbow.md)) |
| [x] | HP-85, 86 and 87 (the HP-85A and B, HP-86B and HP-87XM, with disks: the `hp85` core, [hp85.md](hp85.md)) | **ready** | yes, work: `hp85`, `hp86b`; the 85B's and 87XM's at akso.de | yes: 17 ROM packs, tapes and disks at [series80.org](https://series80.org/) and [kaser.com](https://kaser.com/hp85.html) | yes: series80.org | nothing: HP's own processor is new |
| [x] | Xerox 820 | **ready** | yes, work (`x820`, `x820ii`, `x168`) | yes: 16 disks (MAME), 52 TOSEC files | yes: 72 on Bitsavers | the Z80, SIO, 1771 |
| [x] | Big Board | **ready** | yes, work (`bigboard`, `bigbord2`) | yes: 13 TOSEC files, and the Xerox 820's | yes: schematics on Bitsavers | as the Xerox 820: one group |
| [x] | Ampro | **ready** | yes, works (`ampro`) | yes: 4 disks (MAME), 6 TOSEC files, any CP/M program | yes: 22 on Bitsavers | the Z80, SIO, 1772; needs a terminal |
| [x] | Osborne Vixen | **ready** | yes, works (`vixen`) | yes: 14 disks (MAME) | yes: schematics on Bitsavers | the `osborne` core's parts |
| [x] | NCR Decision Mate V | **ready** | yes, works (`dmv`) | yes: 81 disks (MAME `dmv`) | yes: [hardware manual with schematics](https://oldcomputers.dyndns.org/public/pub/rechner/ncr/dmv/manuals/index.html) | done: the `dmv` core ([dmv.md](dmv.md)) |
| [x] | Zorba | **ready** | yes, preliminary (`zorba`) | yes: 33 disks (MAME), 43 TOSEC files | yes: on Bitsavers | the Z80 and a CRT controller |
| [x] | Otrona Attache | **ready** | yes, imperfect (`attache`) | yes: 9 TOSEC files and MAME's CP/M | yes: service guides and theory on Bitsavers | the Z80, AMD's chips |
| [x] | Visual 1050 | **ready** | yes, preliminary (`v1050`) | yes: 5 disks (MAME), 36 TOSEC files | yes: programmer's technical document | the Z80, 6502 and 6845 |
| [x] | Dimension 68000 (the `dim68k` core, [dim68k.md](dim68k.md); without its processor cards) | **ready** | yes, preliminary (`dim68k`) | yes: 9 disks (MAME) | yes: 63 on Bitsavers | the 68000 |
| [x] | Sage II (the `sage2` core, [sage2.md](sage2.md)) | **ready** | yes, preliminary (`sage2`) | yes: 4 disks (MAME: CP/M-68K, p-System) | yes: 104 on Bitsavers | the 68000; needs a terminal |
| [x] | Corvus Concept (the `concept` core, [concept.md](concept.md)) | **ready** | yes, works (`concept`) | yes: CCOS 1.1a on archive.org, more on Bitsavers | yes: 154 on Bitsavers with the hardware reference | the 68000 |
| [ ] | Tektronix 4051 | good, with a gap | 7 ROMs of the set undumped (`tek4051`); the 4052 separate | yes: 5 ROM packs (MAME), 5 TOSEC files, tapes on GitHub not opened | yes: 61 on Bitsavers, service manuals with them | the 6800; the storage tube is new and is the fun of it |
| [x] | Tandy 2000 | good, with a gap | yes: its two ROMs; the rest of the set are PALs and the keyboard's 8048 (`tandy2k`) | yes: 7 disks (MAME), more on [GitHub](https://github.com/Tandy2K/Tandy2000) | yes: service manual, BIOS disassembled | done: the `tandy2000` core ([tandy2000.md](tandy2000.md)) |
| [ ] | DEC VT180 | good, with a gap | one ROM undumped (`vt180`) | yes: 12 TOSEC files | yes: technical manual | the Z80; the VT100 it sits in is new |
| [ ] | Morrow | good, with a gap | yes, preliminary (`md2`, `md3`, `mpz80`) | yes: 25 disks (MAME) | yes: 112 on Bitsavers, schematics | the Z80; needs a terminal |
| [ ] | SuperBrain | good, with a gap | yes, preliminary (`sbrain`) | part: a start-up disk (MAME), more on archive.org | part: schematics | the Z80 |
| [ ] | Canon Cat | good, with a gap | yes, preliminary (`cat`) | part: three disks written about | yes: 7 on Bitsavers, manuals | the 68000 |
| [ ] | IBM 5100 | good, with a gap | yes: `ibm5100`, `ibm5110` work | part: BASIC and APL are in its ROMs; no tapes found | yes: maintenance manual ([Dunfield](https://www.classiccmp.org/dunfield/ibm5100/index.htm)) | nothing: IBM's PALM processor is new |
| [ ] | GRiD Compass | good, with a gap | yes, imperfect (`grid1101` to `grid1139`) | part: the system's disks; little else was kept | not found | the 8086, 8087 |
| [ ] | Fortune 32:16 | good, with a gap | yes, a skeleton in MAME (`fs3216`) | part: disk images among 95 files on Bitsavers, not opened | yes: 150 on Bitsavers | the 68000; Unix needs its own memory unit |
| [ ] | Professional 350 | good, with a gap | not in MAME; the free emulator Xhomer has what it needs | yes: P/OS 3.2 and Venix 2, with Xhomer | yes: technical manual | the PDP-11 processor; its F-11 has a memory unit |
| [x] | HP 150 | **ready**: yes (`hp150`) | yes, local (28 December 2026): both models; the keyboard's 8041A was never dumped, and a stand-in of ours does its work | yes: 22 floppy disks and four hard disks from archive.org | yes: technical manual | MS-DOS 2.11 and 3.20, Windows 1.03, the touch screen; no printer, no serial mouse |
| [ ] | Eagle | thin | yes for its PCs (`eagle1600`, `eaglepc2`, `eaglespirit`); none for the Eagle II | not found | yes: 18 on Bitsavers, service manual | the `ibmpc` core |

### Japan

| Done | Machine | Verdict | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|---|
| [x] | Sanyo MBC-55x | **ready** | yes, works (`mbc55x`) | yes: 15 disks (MAME), 25 TOSEC files, [more on archive.org](https://archive.org/details/mbc-550-software-disks) | yes: user's guide with a technical part | done: the `mbc55x` core ([mbc55x.md](mbc55x.md)) |
| [ ] | Nintendo Family BASIC | **ready** | the cartridge; the machine is a Famicom | yes: 42 TOSEC tapes; the Famicom's games | yes: nesdev.org has the keyboard and recorder | the 6502; the Famicom's picture and sound chips are new and big |
| [ ] | Sharp MZ-5500 | lacks disks | yes, preliminary (`mz5500`) | a MAME list of July 2025 with five disks, of which no copy was found ([wanted](wanted-media.md)) | yes: [technical reference](https://archive.org/details/mz5500_5600_technical_reference), [technical and service manuals](https://www.manualslib.com/manual/706126/Sharp-Mz-5500.html) | the 8086, uPD7220, AY |
| [ ] | Sharp MZ-6500 | good, with a gap | yes, preliminary (`mz6500`) | not found of its own | part: data with the MZ-5500's | as the MZ-5500: a model of it |
| [ ] | Fujitsu FM R | good, with a gap | not in MAME, not found | yes: 840 TOSEC files for the FM R-50 | yes: open specifications | the `fmtowns` and `ibmpc` cores |
| [ ] | Sord M23, M68 and M100 | good, with a gap | the M23's on archive.org | part: M23 BASIC and disks | yes: 40 on Bitsavers | the Z80 |
| [ ] | Sanyo MBC-200 | thin | yes, works (`mbc200`) | one start-up disk (MAME) | not found | two Z80s |
| [ ] | Casio FP-200 | thin | yes, preliminary (`fp200`) | none found | yes: service manual and library | the 8085 |
| [ ] | NEC PC-8500 | thin | yes, preliminary (`pc8500`), and on archive.org | in its ROMs: CP/M, WordStar | part: a brochure | the Z80, CP/M |
| [ ] | NEC TK-80 and TK-80BS | thin | TK-80 works; the TK-80BS's BASIC is a poor dump | typed; no tapes found | part: circuit and manual, in Japanese | the 8080 |
| [ ] | Sharp MZ-3500 | thin | one ROM undumped (`mz3500`) | not found | yes: service manual | two Z80s, two uPD7220s |
| [ ] | Oki if800 | thin | yes, preliminary (`if800`) | one disk spoken of | not found | the Z80 |
| [ ] | Fujitsu FM-16 beta | thin | yes, preliminary (`fm16beta`) | not found | not found | the FM-11's parts, the 8086 |
| [ ] | Hitachi B16 | thin | yes, preliminary (`b16`); the EX-II's on archive.org | not found | one file on archive.org | the 8088 |
| [ ] | National JR-300, JR-800 and Mybrain | thin | not in MAME; emulators have the JR-800's | not found | JR-800 only: [PockEmul's notes](https://pockemul.com/index.php/national-jr-800-documentation/) | the 6301 |
| [ ] | Mitsubishi Multi 16 | blocked | one ROM, doubtful (`multi16`) | not found | not found | the 8088 |
| [ ] | Sharp MZ-2800 | blocked | not found | not found | an emulator's manual only | the `mz2500` core, the 80286 |
| [ ] | Canon AS-100 and BX-1 | blocked | not found | not found | yes for the AS-100: service manual | the 8088 |
| [ ] | LKIT-16 | blocked | not found | not found | not found | nothing: a new processor |

### Germany, France, Benelux, Italy

| Done | Machine | Verdict | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|---|
| [x] | Prodest PC128S | **ready** | yes, imperfect in MAME (`pro128s`) | yes: 35 disks (MAME), and the Compact's | yes: Welcome guide, magazine on archive.org | the `bbcmicro` core's Master Compact: a new model |
| [x] | Z80NE | **done** ([z80ne.md](z80ne.md)) | yes: five models (`z80ne`); the tapes, NE-DOS, SONE and the floppy BASIC disks locally | yes: 27 tapes and 34 disks (MAME's list and z80ne.com) | yes: z80ne.com and [GitHub](https://github.com/pbetti/ZDS) | done: the `z80ne` core; the Z80, 6847, 1771, SY6545, the KR2376 and the PIOs are shared |
| [ ] | Robotron A 7150 | **ready** | yes, preliminary (`a7150`) | yes, here: every ROM of the A 7100, A 7150 and K 8918, MUTOS 1700 (11 disks), DCP 3.20 and games; no SCP 1700 | yes: ["Rechner und Geräte"](https://www.tiffe.de/Robotron/MMS16/Doku/A7150/) and more | the 8086 |
| [x] | Genie III | built 2026-12-28 (`trs80`, `GenieIII`) | yes (`genie3de`, `src/mame/eaca/genie3.cpp`) | CP/M 2.2, G-DOS 2.1 and 2.4, a games disk: `trs80/genie3` in the local data | yes: user's manual and utilities; schematics not found | the `trs80` core |
| [ ] | Robotron PC 1715 | good, with a gap | yes (`rt1715`, `rt1715w`) | part: CP/M programs; its own disks not found, JKCEMU has some | yes: [manual](https://www.tiffe.de/robotron/PC1715/MANUAL_PC_1715.pdf) | the Z80 and the K 8915's kind of parts |
| [ ] | Kramer MC | good, with a gap | yes, works (`kramermc`) | few: 2 TOSEC files; BASIC, assembler and editor in its ROMs | not found | the Z80 |
| [ ] | Squale | good, with a gap | yes, works (`squale`); on archive.org | few: 2 cartridges (MAME), 5 items on archive.org, FLEX | part: a museum's sheets | the 6809, 1770, AY |
| [ ] | Olympia People | good, with a gap | one ROM undumped (`olypeopl`) | listed, not opened | yes: hardware manual | the 8086 |
| [ ] | Triumph-Adler P2 and P3 | good, with a gap | yes, preliminary (`alphatp1` to `alphatp30`) | listed at oldcomputers.dyndns.org, not opened | yes: there | the 8085 |
| [x] | Philips P2000C | **ready**: yes (`p2000c`) | yes, local (28 December 2026): the main board's, the terminal's and its characters | yes: disks at [electrickery.nl](https://www.electrickery.nl/comp/p2000c/index.html) and z80.eu | yes: [system and service manual](https://electrickery.nl/comp/p2000c/doc/P2000C-SystemRefServiceManual.pdf) | two Z80s |
| [x] | Thomson TO16 | good, with a gap | yes, preliminary (`to16`) | the PC's | part: maintenance manual linked from Wikipedia, not opened | the `ibmpc` core: a new model |
| [ ] | NDR-Klein-Computer | good, with a gap | listed in the books, not as files | part: a 68020 collection on archive.org | yes: the books, schematics and listings | the Z80, 68000, EF9366 |
| [ ] | Elektor SC/MP | good, with a gap | yes (`elekscmp`), and [Elbug's listing](https://bitsavers.org/components/national/scmp/elektor/ELBUG-monitor-listing.txt) | typed from Elektor | yes: Elektor of 1978 | the SC/MP of the MK14 |
| [ ] | Olympia Boss | thin | yes, preliminary (`bossa85`, `bossb85`, `olybossd`) | not found | yes: manuals at oldcomputers.dyndns.org | the 8085, the Z80, uPD765 |
| [ ] | VCS-80 | thin | yes, works (`vcs80`) | typed | not found | the Z80 (U880) |
| [ ] | MC 80 | thin | yes, preliminary (`mc8020`, `mc8030`) | not found | yes: [the MC 80.2x's handbook](https://www.tiffe.de/Robotron/MC80.2X/MC80.2x-Handbuch.pdf) | the Z80 (U880) |
| [ ] | Micral | thin | yes, a skeleton (`micral`) | not found | yes: 27 on Bitsavers | the 8008 or Z80 |
| [ ] | Homebuilt Z80 | blocked | yes (`homez80`) | none | not found | the Z80 |
| [ ] | Tulip System I | blocked | yes, a skeleton (`tulip1`) | not found | not found | the 8086, uPD7220 |
| [ ] | Goupil G1 and G2 | blocked | yes, skeletons (`goupilg1`, `goupilg2`) | not found | not found but a museum's sheets | the 6808 |
| [ ] | Goupil G3 | blocked | not found | not found | not found | the 6809 |
| [ ] | Holborn 6100 | blocked | not found | not found | one item on archive.org | the Z80 |

### Nordic

| Done | Machine | Verdict | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|---|
| [x] | Luxor ABC 1600 (done: the `abc1600` core, [abc1600.md](abc1600.md), ABCenix from floppy and hard disk, with its windows and the mouse) | **ready** | yes, imperfect (`abc1600`) | yes: 23 TOSEC files, ABCenix (MAME, [Bitsavers](http://bitsavers.org/bits/DIAB/)) | yes: archive at abc80.net | the 68008; its own memory unit |
| [x] | Facit DTC | **ready** | yes, works (`dtc`) | yes: the ABC 800's 45 disks (MAME) | yes: the ABC 800's | the `abc800` core: a new model |
| [x] | RC759 Piccoline | **ready**: yes (`rc759`) | yes, local (29 December 2026): four ROMs; the keyboard's processor was never dumped, and code of ours does its work | yes: 32 disks from [Datamuseum](https://datamuseum.dk/wiki/Bits:Keyword/RC/RC759), 17 of which start | yes: there | Concurrent CP/M-86 and Concurrent DOS, colour programs, music, GEM; no mouse, no cassettes; the RC750 Partner is another computer |
| [x] | RC702 Piccolo | **ready** | yes, preliminary (`rc702`) | yes: many disks at [Datamuseum](https://datamuseum.dk/wiki/Bits:Keyword/RC/RC700) | yes: there, and its [BIOS on GitHub](https://github.com/ravn/rc702-bios) | the Z80, 8275, uPD765 |
| [ ] | Mycron | blocked | not found | one item on archive.org | not found | the Z80 |

### Eastern Europe

| Done | Machine | Verdict | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|---|
| [x] | Iskra Delta Partner | **ready** | yes, preliminary (`partner1fg`, `partnerw`, `partnerwfg`), and on archive.org | yes: CP/M hard disk with applications ([Horvat](https://matejhorvat.si/en/slocomp/delta/partner/index.htm)), new games ([GitHub](https://github.com/tstih/idp-sw)) | yes: [a thesis on emulating it](https://www.matejhorvat.si/en/mhthesis.pdf) | the Z80, SIO, EF9367 |
| [x] | Pyldin 601 (done: the `pyldin` core, [pyldin.md](pyldin.md)) | **ready** | yes, works (`pyl601`) | yes: 15 disks (MAME) | yes: [technical text](https://jkfs.petrsu.ru/~yura/pyldin/document/pyl_tex.htm), [free emulator](https://github.com/pdaxrom/pyldin601) | the 6800, 6845, uPD765 |
| [x] | HC-85 to HC-91, HC-2000, HC-91+ | **ready** | yes, work (`hc85`...) | yes: the Spectrum's, and CP/M disks | yes: manuals and port lists ([Chirtoaca](https://sites.google.com/site/georgechirtoaca/documentation)) | the `zxspectrum` core: new models |
| [ ] | TIM-011 | good, with a gap | yes, preliminary (`tim011`) | part: one system disk is said to survive, and newly built programs | yes: magazines, z88dk's page | the HD64180 (Z180) is new |
| [ ] | SAPI-1 | thin | yes, works (`sapi1`, `sapizps2`, `sapizps3`) | not found; sapi.cz refuses scripts | yes: magazines, sapi.cz | the 8080 and Z80 |
| [ ] | PP 01 | thin | yes, preliminary (`pp01`) | not found | not found but in a library | the 8080 |
| [ ] | Bosman 8 | thin | yes: dumps said to be on speccy.pl's wiki, not opened | not found | yes: manual on archive.org, schematics | the Z80, CP/M |
| [ ] | Lola 8 | thin | yes, works (`lola8`) | not found: BASIC in ROM | not found | the 8085, AY |
| [ ] | Cvicny | thin | yes, works (`cvicny`) | typed | not found | the Z80 |
| [ ] | PRAE | thin | yes: on [Chirtoaca's site](https://sites.google.com/site/georgechirtoaca), not opened | not found | yes: manual there | the Z80 |
| [ ] | aMIC | blocked | not found | not found | yes: two books and schematics there | the Z80, 8275 |
| [ ] | TIM-S | blocked | not found | yes: the Spectrum's | not found | the `zxspectrum` core |
| [ ] | TIM-100 | blocked | yes, preliminary (`tim100`) | not found | not found | the 8085 or 8086: sources differ |
| [ ] | Mazovia | blocked | one set of the maker's (`m79152pc`) that is a terminal by its driver; the 1016's BIOS not found | the PC's | not found | the `ibmpc` core |
| [ ] | Microkey | blocked | not found | not found | not found | the Z80 |

### USSR

| Done | Machine | Verdict | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|---|
| [x] | Poisk | **ready** | yes, works (`poisk1`) | yes: 2 disks (MAME) and the PC's | part: MAME's wiki | done: the `poisk` core ([poisk.md](poisk.md)) |
| [x] | Elektronika MS 1502 | **ready** | yes, imperfect (`mc1502`) | yes: 2 disks (MAME) and the PC's | part: MAME's wiki | done: the `poisk` core ([poisk.md](poisk.md)) |
| [x] | ES-1840 to 1849 | **ready** | yes, work (`ec1840`...) | yes: 11 disks (MAME `ec1841`) and the PC's | part: MAME's wiki | the `ibmpc` core: new models |
| [x] | Leningrad | **ready** | the Spectrum's, or `spektrbk` | yes: the Spectrum's | yes: [schematic](https://alex-j-lowry.github.io/leningrd.html) | the `zxspectrum` core |
| [x] | Byte | **ready** | yes, works (`byte`), and better dumps on zxbyte.ru | yes: the factory's tapes and the Spectrum's | yes: [zxbyte.ru](https://zxbyte.ru), with drawings and PROMs | the `zxspectrum` core |
| [x] | Profi | **ready** | yes, preliminary (`profi`) | yes: the Spectrum's and TR-DOS (32 in MAME), its CP/M | yes: articles on Habr and an [FPGA copy](https://github.com/andykarpov/karabas-pro) | the `zxspectrum` clones |
| [x] | KAY | **ready** | yes, preliminary (`kay1024`) | yes: the Spectrum's and TR-DOS | yes: [GitHub](https://github.com/z00m128/kay1024) | the `zxspectrum` clones |
| [ ] | MK-90 | **ready** | yes, preliminary (`mk90`) | yes: programs and cartridges ([Piatek's pages](https://mk.bs0dd.net/piotr433/mk90mc1e.htm)) | yes: hardware written up there | the BK's PDP-11 processor |
| [ ] | MK-85 | **ready** | yes, preliminary (`mk85`) | some: BASIC listings | yes: there | the PDP-11 processor |
| [x] | Iskra 1030 | good, with a gap | yes, preliminary (`iskr1030m`, `iskr1031`) | the PC's | not found | the `ibmpc` core: a new model |
| [ ] | Dubna 48K | good, with a gap | not found, but it is said to be the Spectrum's | yes: the Spectrum's | part: Wikipedia has its clock and chips | the `zxspectrum` core |
| [ ] | Krista | good, with a gap | yes, preliminary (`krista2`) | yes: the Vector-06C's 18 in MAME, if it is as close as its driver says | not found | the `vector06` core |
| [ ] | Okean-240 | thin | yes, preliminary (`okean240`) | not found | not found | the 8080, CP/M |
| [ ] | Unior | thin | yes, preliminary (`unior`) | not found | not found | the 8080, 8275 |
| [ ] | SM-1800 | thin | yes, preliminary (`sm1800`) | not found | yes: [a book](https://computer-museum.ru/books/sm1800.pdf) | the 8080 |
| [ ] | Iskra-226 | thin | its microcode loaded from disk; not found | part: the Wang 2200's | yes: [wang2200.org](https://wang2200.org/iskra-226.html) | nothing: a Wang 2200 is new |
| [ ] | Elektronika 85 | thin | as the Professional 350 | as the Professional 350 | part | with the Professional 350 |

### Asia, Australia, Brazil

| Done | Machine | Verdict | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|---|
| [x] | Bondwell 2, 12 and 14 | **ready** | yes, work (`bw2`, `bw12`, `bw14`) | yes: 12 disks (MAME), 25 TOSEC files | yes: service manual of the 2; none of the 12 and 14 | the Z80, SIO, uPD765, 6845 |
| [x] | Bit 90 | **ready** | yes, works (`bit90`) | yes: the ColecoVision's 331 cartridges (MAME) | yes: [technical notes and programs](https://github.com/b3rendsh/bit90) | done: the `bit90` core ([bit90.md](bit90.md)) |
| [x] | CEC-I | **ready** | yes, work (`cec2000`...) | yes: 17 disks (MAME), tapes and disks on archive.org | part: 29 texts on archive.org, few of them technical | done: the `apple2` core ([apple2.md](apple2.md)) |
| [x] | DREAM 6800 | **ready** | yes, works (`d6800`); public domain by its author, may ship | yes: 5 TOSEC files and CHIP-8's 71 (MAME) | yes: its designer's archive | done: the `dream6800` core ([dream6800.md](dream6800.md)) |
| [x] | Microdigital TK range | **ready** | yes, work (`tk85`, `tk90x`, `tk95`...) | yes: the ZX81's 472 (MAME) and the Spectrum's | part | done: the TK85 ([zx81.md](zx81.md)), TK90X and TK95 ([zxspectrum.md](zxspectrum.md)), TK2000 ([mpf2.md](mpf2.md)) and TK3000 ([apple2.md](apple2.md)) |
| [x] | Ritas do Brasil Ringo R-470 | **ready** | yes (`ringo470`) | yes: the ZX81's | part: manual | done: the `zx81` core ([zx81.md](zx81.md)) |
| [x] | Unitron | **ready** | yes, works (`unitron`...) | yes: the Apple II's | not found, and hardly needed | done: the `apple2` core ([apple2.md](apple2.md)) |
| [ ] | Dynacom and Microdigital Apple II clones | **ready** | yes, work | yes: the Apple II's | not found, and hardly needed | the `apple2` core: new models |
| [ ] | VTech Socrates | good, with a gap | one ROM undumped (`socrates`) | yes: 8 cartridges (MAME) | part: MAME's driver only | the Z80 |
| [ ] | Itautec I-7000 | good, with a gap | yes, preliminary (`i7000`) | yes: 11 cards (MAME); no start-up disk | part: magazines | the Z80 (NSC800), 6845 |
| [x] | MPF-III | **ready**: yes (`apple2`, model `MPF3`) | yes, local (28 December 2026): all of MAME's `mpf3`, from its dumper's github.com/BrettHallen/MicroProfessor (51ed0496), with the keyboard's protocol and schematic | yes: the Apple II's, in part | not found | the `apple2` core: a new model |
| [ ] | Dulmont Magnum | thin | yes, imperfect (`magnum`) | part: WordStar and others in its ROMs | not found | the 80186 of the Nimbus |
| [ ] | Goldstar FC-100 | thin | one ROM undumped (`fc100`) | not found | not found | the Z80, 6847, AY |
| [ ] | Goldstar FC-80 and FC-150 | thin | not found; the FC-150 is a Sord M5 by z88dk's page | yes for the FC-150: the M5's | not found | the `m5` core |
| [ ] | CP-200 | thin | not found; close to the ZX81's | yes: the ZX81's | not found | the `zx81` core |
| [ ] | Dismac D8000 | thin | not found; close to the TRS-80's | yes: the TRS-80's | not found | the `trs80` core |

### More models of what we have

| Done | Machine | Verdict | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|---|
| [x] | CBM 8296 | **ready** | yes, work (`cbm8296`...) | yes: 2 disks (MAME) and the PET's 260 | yes: [service manual](https://bio.nic.funet.fi/pub/cbm/schematics/computers/pet/8296/CBM8296_ServiceManual_DinA4_alle.pdf) | the `pet` core |
| [x] | PC-9821s | **the As and Ce2 done**; no more for now, see [pc98.md](pc98.md), section 10 | yes (`pc9821`...), preliminary | yes: 47 CDs (MAME), 13 TOSEC files, 25 on archive.org | part: the PC-98's | the `pc98` core, the 80486 |
| [x] | Mac Portable | **done 2026-12-25**, see [mac.md](mac.md) | yes, imperfect (`macprtb`) | yes: the Mac's | yes: owner's guide, service papers on Bitsavers | the `mac` core |
| [x] | PowerBook 100 | **done 2026-12-25**, see [mac.md](mac.md) | yes, imperfect (`macpb100`) | yes: the Mac's | yes: schematics | with the Portable |
| [x] | 68040 Macs | **the Quadra 700 done 2026-12-25**, see [mac.md](mac.md) | yes, imperfect (`macqd700`...) | yes: the Mac's | yes: schematics of the Quadra 700 and 660AV | the `mac` core, the Amiga's 68040 |
| [ ] | Amiga 4000T | **ready** | yes (`a4000t`), preliminary | yes: the Amiga's | part | the `amiga` core; its SCSI chip is new |
| [ ] | More makers' MSX machines | **ready** | yes: hundreds of sets | yes: the MSX's | yes | the `msx` core |
| [x] | QX-16 | **ready** | yes: on [archive.org](https://archive.org/details/qx-16-qx-10-roms) and [electrickery.nl](https://electrickery.nl/comp/qx10/diskimages) | yes: MS-DOS and Valdocs, the QX-10's | part: said to be online, not found | done: the `qx10` core ([qx10.md](qx10.md)) |
| [ ] | Atari ST Book | good, with a gap | [listed with comments](https://github.com/sarnau/AtariSTRomListings); no dump found | yes: the ST's | yes: that listing | the `atarist` core |
| [ ] | Timex TC3256 | thin | [a page of it](https://loadzx.com/timexcomputerworld/tc3256); no dump found | yes: the Spectrum's | part | the `zxspectrum` core |
| [ ] | CPC 472 | thin | not found; a 464 with an idle memory chip | yes: the CPC's | part | the `amstradcpc` core |

### Pocket computers

| Done | Machine | Verdict | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|---|
| [x] | TI CC-40 (done: the `cc40` core, [cc40.md](cc40.md)) | **ready** | yes, works (`cc40`) | yes: 8 cartridges (MAME), 8 TOSEC files | yes: technical data, [AtariAge's thread](https://forums.atariage.com/topic/314346-cc-40-technical-thread/) | the TMS7000 of the Exelvision |
| [x] | TI-74 (done: the `ti74` core with the TI-95, [ti74.md](ti74.md)) | **ready** | yes, works (`ti74`, `ti95`) | yes: 5 cartridges (MAME), 3 TOSEC files | part: with the CC-40's | as the CC-40: one group |
| [x] | Sharp PC-1500 (done: the `pc1500` core, [pc1500.md](pc1500.md); the CE-150 and tape are open) | **ready** | yes, preliminary (`pc1500`) | yes: program cards on archive.org | yes: [technical reference](https://albillo.hpcalc.org/publications/SHARP%20Book%20-%20PC-1500%20Technical%20Reference%20Manual.pdf) | nothing: the LH5801 is new |
| [ ] | HP-71B and HP-75 | **ready** | for free emulators ([Emu71](https://hp.giesselink.com/Emu71/Emu71.htm), [Emu75](https://www.jeffcalc.hp41.eu/emu75)); not in MAME | yes: modules, at the same places | yes: HP's internal design papers | nothing: two new processors |
| [ ] | Casio PB-100 | thin | not found | yes: 99 TOSEC files, for it and the PB-1000 | part: Piatek's hardware notes | nothing: a new processor |
| [ ] | Casio PB-700 and FX-702P | thin | not found | listings | part: Piatek's hardware notes | nothing: a new processor |
| [ ] | Sharp PC-1211 | blocked | not found | listings | yes: service manual | nothing: a new processor |

### Workstations and PDAs

| Done | Machine | Verdict | Firmware | Software | Documents | What we have for it |
|---|---|---|---|---|---|---|
| [ ] | NeXT | **ready** | yes, imperfect or preliminary (`next`...) | yes: NeXTSTEP 3.2 and 3.3, OpenStep 4.2 (MAME) | yes: 31 on Bitsavers; [Previous](https://github.com/itomato/Previous) is GPL-2.0-or-later | the 68030 and 68040; the rest is new |
| [ ] | HP 9000/300 | **ready** | yes (`hp9k310` to `hp9k382`) | yes: 18 disks (MAME: BASIC, Pascal, HP-UX) | yes: 118 on Bitsavers | the 68010 to 68040 |
| [ ] | Apollo | **ready** | yes, imperfect (`dn3500`...) | yes: Domain/OS 10.4 (MAME, archive.org) | yes: 109 on Bitsavers | the 68020 and 68030 |
| [ ] | AT&T UNIX PC | **ready** | yes (`3b1`), preliminary | yes: the Foundation set on Bitsavers | yes: 77 there; [FreeBee](https://github.com/philpem/freebee) shows the way | the 68010; its own memory unit |
| [ ] | SGI Indy | **ready** | yes, imperfect (`indy_4610`...) | yes: IRIX | part | nothing: MIPS is new, and slow even in MAME |
| [ ] | Xerox Alto | **ready** | yes, preliminary (`alto1`, `alto2`) | yes: 242 files on Bitsavers | yes: 276 there | nothing: a microcoded machine |
| [ ] | Xerox Star | **ready** | not in MAME; Darkstar (BSD-2) has what it needs | yes: ViewPoint and Interlisp-D [on Bitsavers](http://bitsavers.org/bits/Xerox/8010/) | yes: 215 there | nothing: a microcoded machine |
| [ ] | PERQ | **ready** | yes, preliminary (`perq`) | yes: seven systems with [PERQemu](https://github.com/skeezicsb/PERQemu) | yes: 89 on Bitsavers | nothing: a microcoded machine |
| [ ] | Sun 2 and 3 | **ready** | yes, preliminary (`sun2_120`, `sun3_60`...) | yes: SunOS, NetBSD | yes: architecture manuals on Bitsavers | the 68010 and 68020; its own memory unit |
| [ ] | Psion Series 5, Revo and Series 7 | **ready** | yes, preliminary (`psion5mx`...) | yes: shareware; 12 TOSEC files | yes: the chip's data sheet, [WindEmu](https://github.com/Treeki/WindEmu) | the ARM of the Archimedes; the rest is new |
| [ ] | BeBox | **ready** | yes, preliminary (`bebox`) | yes: BeOS 1.1 and 4.5 (archive.org, MAME) | yes: NetBSD's hardware list | nothing: PowerPC is new |
| [ ] | Newton | good, with a gap | yes, preliminary (`newtonmp`...), and on archive.org | yes: UNNA's archive | part: a service manual; two free emulators' sources | the ARM of the Archimedes; the rest is new |
| [ ] | Commodore 900 | good, with a gap | yes, preliminary (`c900`) | part: a hard disk's image at [Datamuseum](https://datamuseum.dk/wiki/Bits:Keyword/CBM900) | yes: Coherent's manuals there | the Z8001 of the M20 |

### Skipped before

No usable ROMs were found for the ComPAN 8, Baby 2650 and Sony SMC-70 (the FP-1000 is done, 2026-12-29), and no software for the NEC PC-100, MUPID II,
Irisha and PEL Galeb.
