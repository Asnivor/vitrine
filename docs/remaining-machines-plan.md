# The remaining machines: groups and plan

Written 2026-12-23. The user asked for every machine left on [remaining-machines.md](remaining-machines.md) to be researched, grouped by
what one agent can do well, planned and queued. Checked for each: the ROMs and software lists in MAME's sets, TOSEC, the state of MAME's driver
(a reference for behaviour, read at its current version), and what Vitrine already has.

A group is made of machines that share a processor, chips or disk format, or that are small enough to be done one after another.
Within a group the order is easiest and best supplied first, so that whatever is merged is useful even if the rest waits.

## Order

| # | Group | Machines | Waits for |
|---|---|---|---|
| 1 | [American games computers](#usgames) | Bally Astrocade; APF M-1000 and Imagination Machine; VideoBrain; Interact; Compucolor II | a free place |
| 2 | [Apple Lisa](#lisa) | Lisa 1, Lisa 2 and 2/10, Macintosh XL | written, see [lisa.md](lisa.md) |
| 3 | [Luxor ABC family](#abc) | ABC 80; ABC 800 C and M; ABC 802; ABC 806 | a free place |
| 4 | [Apple III and Apple I](#apple3) | Apple III and III Plus; Apple I | merged |
| 5 | [RCA 1802 machines](#cdp1802) | COSMAC VIP; Netronics ELF II; COMX-35; Pecom 32 and 64; Telmac 1800, 2000 and TMC-600 | merged |
| 6 | [Portable CP/M machines](#cpm) | Osborne 1 and Executive; Kaypro II, 4 and 10; Epson QX-10 | written, see [osborne.md](osborne.md), [kaypro.md](kaypro.md) and [qx10.md](qx10.md) |
| 7 | [80186 machines](#i186) | RM Nimbus PC-186; TeleNova Compis; Mindset; Philips :YES | merged: [nimbus.md](nimbus.md), [compis.md](compis.md), [mindset.md](mindset.md), [philips-yes.md](philips-yes.md) |
| 8 | [Japanese Z80 machines](#japanz80) | Sony SMC-777 (and SMC-70 if its ROMs turn up); Casio FP-1000 and FP-1100; Sanyo PHC-25; Bandai RX-78; Mitsubishi Multi 8 | merged |
| 9 | [One-offs from Belgium, the UK, Australia and New Zealand](#oddities) | DAI; Applix 1616; Powertran Cortex; Transam Triton; Aamber Pegasus; Poly-1 | merged |
| 10 | [Korea, Hong Kong and Brazil](#asia) | Samsung SPC-1000 and SPC-1500; CCE MC-1000 (the GEM 1000); VTech Laser 350, 500 and 700; Excalibur 64 | written, see [spc1000.md](spc1000.md), [mc1000.md](mc1000.md), [laser500.md](laser500.md) and [excalibur64.md](excalibur64.md) |
| 11 | [MS-DOS machines that aren't PC compatible](#dos8088) | ACT Apricot PC, Xi, F1 and Portable; Victor 9000 (Sirius 1); Zenith Z-100; NEC PC-100 | a free place |
| 12 | [Japanese 6800 and 6809 machines](#japan68) | Hitachi Basic Master Jr and Level 3 and S1; National JR-100 and JR-200 | merged |
| 13 | [Czechoslovakia, East Germany and Estonia](#easta) | IQ 151; Ondra; Robotron A 5105; Juku E5101 | done |
| 14 | [S-100 and Heathkit machines](#s100) | Processor Technology Sol-20; MITS Altair 8800; IMSAI 8080; Heathkit H8 and H89 | a free place |
| 15 | [European Z80 school and office machines](#z80eu) | Research Machines 380Z and 480Z; Tiki 100 (Kontiki); Triumph-Adler alphaTronic PC; MUPID II | done, but for the MUPID (no software) |
| 16 | [Epson HX-20 and Sega AI Computer](#epsonsega) | Epson HX-20; Sega AI Computer | a free place |
| 17 | [Single-board computers](#boards) | KIM-1, SYM-1, AIM-65; MK14; TEC-1; PMI-80; LC 80; Signetics Instructor 50 | a free place |
| 18 | [Soviet machines, second part](#ussr3) | DVK-1 to DVK-3; UT-88; Micro-80; Partner 01.01 | done; the Irisha is left out |
| 19 | [Hungary, Yugoslavia and Romania](#eastb) | HomeLab 2, 3 and 4 with BraiLab; Galeb; Orao; CoBra | zxclones2 merged, for the CoBra only |
| 20 | [Last models of existing cores](#models3) | Atari STacy; Macintosh Classic; Apple IIc Plus; Ivel Ultra | falcon, colourmac merged (they change those cores) |
| 21 | [Olivetti M20](#m20) | Olivetti M20 | written, see [m20.md](m20.md) |
| 22 | [Peters Plus Sprinter](#sprinter) | Sprinter Sp2000 | zxclones2 merged |
| 23 | [Commander X16](#x16) | Commander X16 | merged, see [x16.md](x16.md) |
| 24 | [ZX Spectrum Next and Elwro 800 Junior](#specnext) | ZX Spectrum Next; Elwro 800 Junior | zxclones2 merged (it changes the Spectrum core) |
| 25 | [MEGA65](#mega65) | MEGA65 | c65 merged (it is built on that core) |
| 26 | [More Tandy relatives](#tandy2) | Olivetti M10; NEC PC-8201; Meritum I and II; Prologica CP-500 | trs80b merged, for the Meritums and the CP-500 |
| 27 | [6502 relatives and the Micro-Professors](#six502b) | Oric Telestrat; Laser 128; Micro-Professor MPF-II; Micro-Professor MPF-I (and MPF-IP) | boards merged, for the MPF-I; models3 after it, for the Laser 128 (both change apple2) |
| 28 | [Z80 portables with an LCD](#z80lcd) | Epson PX-8 and PX-4; Amstrad NC100 and NC200; Canon X-07 | a free place |
| 29 | [Machines round a TMS9918-like picture](#vdp3) | NABU PC; PK8000 (Vesta, Hobby); TI-99/8 | a free place |
| 30 | [Fujitsu FM-11](#fm11) | Fujitsu FM-11 (EX, AD2) | a free place |

Rows 23 to 30 were asked for on 2026-12-24.

An agent starts when a place is free (four at most since 2026-12-24) and what it waits for is on `main`. If the next one has to wait, the one after it goes first.

## The same for every group

1. **Boot:** the first model to its prompt, with keyboard and picture, as one build.
2. **Media:** every kind the machine used, loading real software, with readers in the shared folders so that the media tool gets them too.
3. **The other models,** each with its card, parts, preset, keyboard and document.
4. **Accuracy and finish:** timing, sound, states, determinism, speed of at least 1.5 times, the shelf and the typed loading commands.

A model that doesn't run real software isn't offered; the machine's document says why.

## <a id="usgames"></a>American games computers

- **Machines:** Bally Astrocade; APF M-1000 and Imagination Machine; VideoBrain; Interact; Compucolor II.
- **Hardware:** The machines with the most games on the list. The Interact is the Hector's ancestor and becomes a model of that core. New: the Astrocade's custom video and sound, the F8 CPU, the Compucolor's disk and SMC 5027.
- **Order and risks:** Interact, Astrocade, APF (cartridge, then tape and disk), Compucolor II, VideoBrain.

## <a id="lisa"></a>Apple Lisa

- **Machines:** Lisa 1, Lisa 2 and 2/10, Macintosh XL.
- **Hardware:** The 68000, the Z8530 and the 800K drives are here from the Macintosh. New: the Lisa's memory management, its COP421 keyboard and clock, the Twiggy and Sony drive controller (a 6504), and the ProFile hard disk on the parallel port.
- **Order and risks:** Boot ROM and its tests; Lisa Office System from a ProFile; then the Workshop, Xenix and MacWorks (the XL). Lisa 1 only if a Twiggy disk starts.

## <a id="abc"></a>Luxor ABC family

- **Machines:** ABC 80; ABC 800 C and M; ABC 802; ABC 806.
- **Hardware:** One Swedish line with one bus, one disk system (UFD-DOS) and related BASICs.
- **Order and risks:** ABC 80 with tape (its SN76477 is here), then the 800 family with the ABC 830 and 832 drives. The ABC 1600 is a 68008 office machine of its own: leave it out.

## <a id="apple3"></a>Apple III and Apple I

- **Machines:** Apple III and III Plus; Apple I.
- **Hardware:** Both are Apple 6502 machines, and the disk and keyboard code is here from the Apple II. The III adds banked extended addressing and its own video modes; the I is a terminal, a 6820 and a cassette port.
- **Order and risks:** Apple I first (a day-one win), then the III: SOS from disk, Business BASIC, the Apple II emulation disk, the games that exist.

## <a id="cdp1802"></a>RCA 1802 machines

- **Machines:** COSMAC VIP; Netronics ELF II; COMX-35; Pecom 32 and 64; Telmac 1800, 2000 and TMC-600.
- **Hardware:** All use the CDP1802, which Vitrine lacks, with the CDP1861 or CDP1869/1870 video. One CPU and two video chips give the whole group.
- **Order and risks:** CPU with its timing tests, VIP with CHIP-8 programs, ELF II, then the 1869 machines: COMX-35, Pecom, TMC-600.

## <a id="cpm"></a>Portable CP/M machines

- **Machines:** Osborne 1 and Executive; Kaypro II, 4 and 10; Epson QX-10.
- **Hardware:** Z80, uPD765 and WD1793 are here, and all three run the same kind of CP/M disk, so one boot path and one set of checks serves them. The QX-10 adds the 7220 (here) and Valdocs.
- **Order and risks:** Osborne 1, Kaypro II, 4, the 10's hard disk, QX-10, Executive (MAME's doesn't work). The media tool should list each one's disks.

## <a id="i186"></a>80186 machines

- **Machines:** RM Nimbus PC-186; TeleNova Compis; Mindset; Philips :YES.
- **Hardware:** The 80186 is here. Three of the four are school or graphics machines of about 1984 with their own video.
- **Order and risks:** Nimbus (the most software: UK schools), Mindset (its own blitter), Compis (7220 video, here). The :YES last: MAME's doesn't work. Its DOS Plus system disk has been found since.

## <a id="japanz80"></a>Japanese Z80 machines

- **Machines:** Sony SMC-777 (and SMC-70 if its ROMs turn up); Casio FP-1000 and FP-1100; Sanyo PHC-25; Bandai RX-78; Mitsubishi Multi 8.
- **Hardware:** Z80, SN76489, MC6847, 6845 and AY are here. The FP-1100 needs a new CPU for its second processor, the uPD7801.
- **Order and risks:** PHC-25 and RX-78 first, then the SMC-777, then the FP-1100. The Multi 8 last: MAME's doesn't work and no software list exists.

## <a id="oddities"></a>One-offs from Belgium, the UK, Australia and New Zealand

- **Machines:** DAI; Applix 1616; Powertran Cortex; Transam Triton; Aamber Pegasus; Poly-1.
- **Hardware:** Unrelated machines, each fairly small. Processors are here: 8080, 68000, TMS9995 (from the TMS9900 family), 6809.
- **Order and risks:** DAI first (the best library of the group), Pegasus, Applix, Triton, Cortex, Poly-1 (MAME's doesn't work). Four versions of the Triton's ROMs are here.

## <a id="asia"></a>Korea, Hong Kong and Brazil

- **Machines:** Samsung SPC-1000 and SPC-1500; CCE MC-1000 (the GEM 1000); VTech Laser 350, 500 and 700; Excalibur 64.
- **Hardware:** Small Z80 machines made of parts that are here: MC6847, AY, 6845. The MC-1000 is a GEM 1000, so one core gives both names.
- **Order and risks:** SPC-1000, MC-1000, Lasers, Excalibur 64, SPC-1500.

## <a id="dos8088"></a>MS-DOS machines that aren't PC compatible

- **Machines:** ACT Apricot PC, Xi, F1 and Portable; Victor 9000 (Sirius 1); Zenith Z-100; NEC PC-100.
- **Hardware:** 8086 and 8088 are here, as are the 8253, 8259 and Z80SIO. Each has its own video, keyboard and disk format (the Victor's drives change speed by zone).
- **Order and risks:** Apricot PC and Xi, then the Victor, then the F1 and Portable (MAME's don't work). Z-100 and PC-100 last: there is no software list for either, so offer them only if real software starts.

## <a id="japan68"></a>Japanese 6800 and 6809 machines

- **Machines:** Hitachi Basic Master Jr and Level 3 and S1; National JR-100 and JR-200.
- **Hardware:** The 6800 family and 6809 are here. The two makers' small machines are alike in shape.
- **Order and risks:** Basic Master Jr and JR-100, then Level 3 with disks, then the JR-200, whose MN1271 and sub-processor MAME only simulates: work it out from the ROM.

## <a id="easta"></a>Czechoslovakia, East Germany and Estonia

- **Machines:** IQ 151; Ondra; Robotron A 5105; Juku E5101.
- **Hardware:** 8080 and Z80 machines with parts that are here (8255, 8253, U880 family, uPD765, 7220 in the A 5105).
- **Order and risks:** IQ 151 with its cartridges and Amos disks, Ondra and its tapes, Juku with its mouse and disks, A 5105 (MAME's has no sound and no tape).

## <a id="s100"></a>S-100 and Heathkit machines

- **Machines:** Processor Technology Sol-20; MITS Altair 8800; IMSAI 8080; Heathkit H8 and H89.
- **Hardware:** 8080 and Z80 machines used through a terminal or a memory-mapped text card, with front panels. One terminal and one panel serve them.
- **Order and risks:** Sol-20 first (own video and many tapes), then the H89, then the Altair and IMSAI with a serial terminal and a disk controller, then the H8 with its panel.

## <a id="z80eu"></a>European Z80 school and office machines

- **Machines:** Research Machines 380Z and 480Z; Tiki 100 (Kontiki); Triumph-Adler alphaTronic PC; MUPID II.
- **Hardware:** Four Z80 machines with disk systems and their own video; none shares a core with the CP/M portables.
- **Order and risks:** Tiki 100 and alphaTronic (both work in MAME), the 380Z, then the 480Z (its ROMs are here). MUPID is a videotex terminal: offer it only if there is something to run.

## <a id="epsonsega"></a>Epson HX-20 and Sega AI Computer

- **Machines:** Epson HX-20; Sega AI Computer.
- **Hardware:** Two one-off machines small enough for one agent. The HX-20 has two HD6301s (the 6801 is here) and an LCD; the Sega has a V20 (here), a V9938-type picture and tapes with narration on one channel.
- **Order and risks:** HX-20: LCD, micro-cassette, printer, ROM cartridges. Sega AI: cards, then its tapes with the narration heard. MAME's Sega has open points with its tapes.

## <a id="boards"></a>Single-board computers

- **Machines:** KIM-1, SYM-1, AIM-65; MK14; TEC-1; PMI-80; LC 80; Signetics Instructor 50.
- **Hardware:** They have a hex keypad and LED digits, so the work is one drawn board: digits, keys and lamps, clicked with the mouse. New CPUs: SC/MP and 2650.
- **Order and risks:** Write that board part once with the KIM-1, then the 6502 boards, the Z80 and 8080 ones, the MK14, the Instructor 50. The Baby 2650's ROM is not in the sets: only if found.

## <a id="ussr3"></a>Soviet machines, second part

- **Done:** DVK-1 to DVK-3 ([dvk.md](dvk.md)); UT-88, Micro-80, Radio-99DM and Kristall-2 ([ut88.md](ut88.md)); Partner 01.01 ([radio86rk.md](radio86rk.md) §12). **Left out:** the Irisha. MAME has its ROMs, but no software was found.
- **Hardware:** UT-88, Micro-80 and Partner are relatives of the Radio-86RK core. The DVK needs the BK's PDP-11 processor.
- **Order and risks:** UT-88, Micro-80 and Partner as the Radio-86RK's neighbours, then the DVK (RT-11 and its games; its ROMs have to be found, as MAME has only the terminal). Irisha only if software turns up: MAME knows of none, and none was found by 2026-12-24, so it is left out.
- **Waits for:** redlib-a merged (the PDP-11 processor).

## <a id="eastb"></a>Hungary, Yugoslavia and Romania

- **Machines:** HomeLab 2, 3 and 4 with BraiLab; Galeb; Orao; CoBra.
- **Hardware:** Three small 6502 or Z80 lines; the CoBra is a Spectrum 48K compatible with CP/M and joins the Spectrum core.
- **Order and risks:** HomeLab and BraiLab (speech), Orao and its tapes, Galeb. CoBra last: its ROMs are said to be on Romanian enthusiasts' sites, so find them first.
- **Waits for:** zxclones2 merged, for the CoBra only.

## <a id="models3"></a>Last models of existing cores

- **Machines:** Atari STacy; Macintosh Classic; Apple IIc Plus; Ivel Ultra.
- **Hardware:** Small additions to three cores, in one go. The Ivel Ultra is an Apple II clone, whose ROMs a newer MAME set has.
- **Order and risks:** STacy: the ST's ROMs, its LCD and battery. Classic: its ROM disk. IIc Plus: the 65C02 at 4 MHz with its cache and the 3.5-inch drive.
- **Waits for:** falcon, colourmac merged (they change those cores).

## <a id="m20"></a>Olivetti M20

- **Machines:** Olivetti M20.
- **Hardware:** The only Z8001 machine on the list: a new 16-bit CPU with segmentation, which is most of the work.
- **Order and risks:** CPU with its own tests, boot ROM, PCOS from disk, BASIC and its graphics; then the 8086 card.

## <a id="sprinter"></a>Peters Plus Sprinter

- **Machines:** Sprinter Sp2000.
- **Hardware:** A Spectrum compatible with a Z84C15 at 21 MHz, an FPGA loaded at start-up, its own video modes, IDE and the Estex system.
- **Order and risks:** Its own core beside the Spectrum's. MAME's driver works, and seven versions of its ROM are here.
- **Waits for:** zxclones2 merged.

## <a id="x16"></a>Commander X16

- **Machines:** Commander X16.
- **Hardware:** The 8-Bit Guy's new 8-bit computer (2023): a 65C02 (or 65C816) at 8 MHz, banked RAM and ROM, the VERA video, PSG and PCM chip, a YM2151, two 6522s, an SMC and an SD card.
- **Order and risks:** The 65C02, 65C816, YM2151, 6522 and SD card image reading are here already. New: VERA and the SMC. Its emulator says BSD; check each file. The ROM is BSD in part, but its KERNAL and BASIC are licensed for the X16 only: local only, never shipped. Boot, SD card, sprites and layers, sound, then games.
- **Waits for:** a free place.

## <a id="specnext"></a>ZX Spectrum Next and Elwro 800 Junior

- **Machines:** ZX Spectrum Next; Elwro 800 Junior.
- **Hardware:** The Next: a Z80N at up to 28 MHz, Layer 2, tilemap, hardware sprites, copper, DMA, three AY chips, 1 to 2 MB and an SD card. The Elwro: a Polish Spectrum 48K that also runs CP/J from disk.
- **Order and risks:** The Elwro first, as a model of the Spectrum core. The Next as its own core. MAME's `tbblue` is a reference for behaviour, if its files' licences allow; the FPGA's VHDL is GPL-3 as reported (read its own file). NextZXOS and the ROMs are local only. A program in .nex first, then the SD card and NextZXOS.
- **Waits for:** zxclones2 merged (it changes the Spectrum core).

## <a id="mega65"></a>MEGA65

- **Machines:** MEGA65.
- **Hardware:** The C65's modern successor: a 45GS02 at 40 MHz, the VIC-IV, four SIDs, an SD card and 8 MB of attic RAM.
- **Order and risks:** Built on the C65's CPU, VIC-III and DMA. Reference: the MEGA65 book and mega65-core, after reading their licences. The closed ROM is local only; the open ROMs (GPL-3) could ship, if their licence file agrees.
- **Waits for:** c65 merged (it is built on that core).

## <a id="tandy2"></a>More Tandy relatives

- **Machines:** Olivetti M10; NEC PC-8201; Meritum I and II; Prologica CP-500.
- **Hardware:** The M10 and PC-8201 are the TRS-80 Model 100's sisters (one Kyocera design, 80C85) and become models of `m100`. The Meritums are Polish Model I clones (U880, their own port chips and disk unit), the CP-500 a Brazilian Model III: models of `trs80`.
- **Order and risks:** PC-8201 (most software), M10, CP-500, Meritum I, then II with its disks.
- **Waits for:** trs80b merged, for the Meritums and the CP-500.

## <a id="six502b"></a>6502 relatives and the Micro-Professors

- **Machines:** Oric Telestrat; Laser 128; Micro-Professor MPF-II; Micro-Professor MPF-I (and MPF-IP).
- **Hardware:** The Telestrat is an Oric with a second 6522, a 6551, banked cartridges and its own disk controller. The Laser 128 is a IIc compatible. The MPF-II is Multitech's near Apple II with its own keyboard and picture. The MPF-I is a Z80 trainer for the boards core.
- **Order and risks:** Telestrat (its software is here), Laser 128, MPF-II, MPF-I with its printer, sound and speech boards.
- **Waits for:** boards merged, for the MPF-I; models3 after it, for the Laser 128 (both change apple2).

## <a id="z80lcd"></a>Z80 portables with an LCD

- **Machines:** Epson PX-8 and PX-4; Amstrad NC100 and NC200; Canon X-07.
- **Hardware:** CMOS Z80s with a flat screen, ROM or card slots and serial or cassette storage. The LCD drawing, the uPD765, PCMCIA cards and the RP5C01-like clocks have relatives here (Z88, Model 100, PCW).
- **Order and risks:** NC100 and NC200 (cards; the 200's floppy), PX-8 (CP/M in ROM, its 6301 and 7508 helpers, microcassette, TF-20 or PF-10 drives), PX-4, then the X-07 (NSC800, cassette and cards; much software).
- **Waits for:** a free place.

## <a id="vdp3"></a>Machines round a TMS9918-like picture

- **Machines:** NABU PC; PK8000 (Vesta, Hobby); TI-99/8.
- **Hardware:** NABU: a Z80, TMS9918A, AY-3-8910 and a network adapter that fed it programs, plus a floppy unit. PK8000: a Soviet 8080 machine with MSX-like BASIC and picture. TI-99/8: a TMS9995 with a memory mapper, Pascal and Extended BASIC II built in.
- **Order and risks:** NABU with the adapter answered from local files (no network), PK8000 with tapes and disks, the TI-99/8 as a model beside the TI-99/4A. Its GROM, speech and mapper are most of the risk.
- **Waits for:** a free place.

## <a id="fm11"></a>Fujitsu FM-11

- **Machines:** Fujitsu FM-11 (EX, AD2).
- **Hardware:** The FM-7's business sister: two 6809s (OS-9), an 8088 card (CP/M-86), 640 by 400 colour and big floppies.
- **Order and risks:** Extends the FM-7 family's sub-CPU and drives. Boot to F-BASIC, OS-9, then the 8088. Look for software first: offer it only if something real runs.
- **Waits for:** a free place.

## Parked: no ROM found

- **Interak 1, PSI Comp 80 and ComPAN 8:** neither MAME's sets nor a web search on 2026-12-23 gave a ROM dump or an emulator.
  Documents exist for the Interak and the PSI Comp 80 (Wireless World, 1979 to 1980). They come back if a dump turns up.
- Also not in MAME's sets, and looked for by their group's agent: SMC-70, Baby 2650 and the DVK. The CoBra's boot ROM is here, its other ROMs perhaps not.
