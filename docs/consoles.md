<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Games consoles: a survey for the coverage plan

Research, 27 December 2026. It lists the games consoles and console-like systems sold since 1972, what each is made of, what
exists to build and test it from, and how they group by the work they need. Sections 1 to 6 are the facts and set no
schedule: that is section 7. Nothing was built or run for it.

The list has 201 entries in 44 groups; 81 entries are done. An entry is one system or one family that shares its hardware, so
the number of consoles by name is much higher.

## 1. How to read it

**What can't be complete.** These have no full list anywhere that was found, and each stands here as one entry or a few:

- Pong-type consoles. Wikipedia's list has 1,036 first-generation consoles and says it is incomplete.
- Famiclones and other copies of the NES, Mega Drive and Master System.
- TV games that plug straight into a television. MAME alone has about 200 on XaviX, Sunplus and Elan chips.
- Built-in LCD, LED and fluorescent games.
- Android boxes, handhelds made for emulators, handheld PCs, and maker boards.
- Learning toys with cartridges outside VTech, LeapFrog, Sega, Mattel and Bandai.

**Sources.** A date's mark says where it is from: [W] Wikipedia, [M] MAME's source, [S] another page found by search. MAME's
year is often a part's date. Hardware is from MAME's drivers for systems that have one, and from Wikipedia for the large consoles
from the Dreamcast on. "unverified:" stands before what is known to be in doubt, and covers the words up to the next comma or
semicolon.

**What wasn't checked one by one.** These cells carry no mark, but come partly from general knowledge: launch dates in second and
third regions, memory sizes and sound details of the well-known consoles before the Dreamcast, lists of cartridge chips, and
the good, partial or poor mark for documents. The addresses of the main documents were opened, not read through. Check a figure
against a data sheet before code relies on it.

**Software.** NI is No-Intro, RD is Redump, TS is TOSEC, ML is a MAME software list (its name follows). The NI, RD and TS marks
come from libretro's copies of the lists: Redump's site couldn't be reached and No-Intro's shows its terms only. TOSEC's coverage
is wider than that copy, so a missing TS means "not seen". The entries say that dumps are catalogued, not that they may be shared.

**Firmware.** "Dumped" means that MAME or an emulator lists it by checksum. No ROM was downloaded. Where nothing is said about a
free replacement, none was looked up or found.

**Memory** is main, then video, then sound. K and M are kilobytes and megabytes.

## 2. The consoles by generation

### First generation: ball games and other fixed games (1972 to 1977)

These have no program and, with a few exceptions, nothing to dump. Clock, memory and firmware mean little here. The games are the circuit.

Hardware:

| No. | Name and maker | First release; regions | Processor | Video | Sound | Memory | Media |
|---|---|---|---|---|---|---|---|
| 1 | Magnavox Odyssey (Magnavox, by Sanders) | Sep 1972 [W]; US | none: discrete diodes and transistors | spot generators and a gate matrix, on a TV overlay | none | none | 6 circuit cards that only join pins |
| 2 | Odyssey copies: Overkal (Inter Electrónica, Spain), Telematch (Argentina), Odyssee (ITT/Lorenz, Germany) | 1973 to 1974 [W, S]; the Overkal's sales Feb or Mar 1974 [S] | discrete | as the Odyssey | none | none | cards, or push buttons on the Overkal |
| 3 | Ping-O-Tronic (Zanussi), Videomaster Home TV Game, VideoSport MK2 and other discrete ball games | unverified: 1974; Italy, UK | discrete TTL | bats, ball, net | unverified: none or beeps | none | built in |
| 4 | Odyssey 100 to 500 (Magnavox), Tele-Game ES 2201 (Philips) | 1975 [W]; US, Netherlands | discrete; unverified: later Texas Instruments chip sets | bats and ball | beeps | none | built in; ES 2201: cards |
| 5 | TV Tennis Electrotennis (Epoch) | 12 Sep 1975 [W]; Japan | discrete, Magnavox licence | bats and ball, sent by radio to the TV | none | none | built in |
| 6 | Home Pong, Super Pong and later (Atari, Sears Tele-Games) | late 1975 [W]; US | Atari C010073 and kin, one custom chip | bats and ball | beeps | none | built in |
| 7 | AY-3-8500 family consoles: Telstar, TV Fun, Binatone TV Master, Telejogo, BSS 01 and hundreds more | 1976 [W]; worldwide | General Instrument AY-3-8500, then 8550, 8600, 8610, 8700 | in the chip | in the chip | none | built in |
| 9 | Other one-chip families: MPS 7600, TMS1955/1965, MM57100, SN76460 | 1976 on [W]; worldwide | MOS, Texas Instruments, National | in the chip | in the chip | MPS 7600: 512 words of ROM | built in |
| 11 | PC-50x family (Soundic SD-050, Hanimex, Radofin and others) | 1977 [W]; Europe | none in the console | AY-3-8xxx chip in each cartridge | in the cartridge | none | cartridges with their own chip |
| 12 | Telstar Arcade (Coleco) | 1977 [W, S]; US | MPS 7600 variant in each cartridge | in the cartridge | in the cartridge | 512 words of ROM a chip | 4 triangular cartridges |
| 13 | Video Mate TV Jack 1000 to 5000 (Bandai), TV Game System 10 and TV Block (Epoch) | 1977 on [S]; unverified: Epoch's dates; Japan | one-chip games | in the chip | beeps | none | built in; Jack 5000 (1978) takes PC-50x-like cartridges |
| 16 | Color TV-Game 6, 15, Racing 112, Block Kuzushi, Computer TV Game (Nintendo) | 1977 to 1980 [W]; unverified: 1 Jun 1977; Japan | unverified: Mitsubishi custom chips; the last an 8080 arcade board | in the chip | beeps | none | built in |

Firmware, documents, software and open source:

| No. | Name | Firmware | Documents | Software to test with | Open source, with its licence |
|---|---|---|---|---|---|
| 1 | Magnavox Odyssey | none | good: schematics, poor scans; pong-story.com | 28 games, all rules and overlays; nothing to dump | Magnavody and OdySim, both described as open source, licences unchecked |
| 2 | Odyssey copies | none | partial: prehistoricgaming.com | none needed | none found |
| 3 | Ping-O-Tronic | none | poor: some schematics on pong-story.com | none needed | none found |
| 4 | Odyssey 100 to 500 | none | partial: Odyssey 100 schematics exist [S] | none needed | none found |
| 5 | TV Tennis Electrotennis | none | poor | none needed | none found |
| 6 | Home Pong, Super Pong and later | none | partial: the arcade Pong is fully traced | none needed | MAME nl_pong.cpp (the arcade board) BSD-3 |
| 7 | AY-3-8500 family consoles | none | good: dies photographed, netlist traced [S] | none needed | AY-3-8500-MiSTer, no licence file; one of four sampled files says GPL-2+ |
| 9 | Other one-chip families | the MPS 7600's inner ROM; unverified: whether dumped | partial: 7600 dies photographed (Sean Riddle) [S] | none needed | none found |
| 11 | PC-50x family | none | partial: pong-story.com/pc-50x.htm | about 8 cartridges; nothing to dump but the dies | none found |
| 12 | Telstar Arcade | the chips' inner ROM; unverified: whether dumped | partial: dies of 7600-001 and -002 photographed [S] | 4 cartridges | none found |
| 13 | Video Mate TV Jack 1000 to 5000 | none | poor: nicole.express on the TV Jacks | none needed | none found |
| 16 | Color TV-Game 6, 15, Racing 112, Block Kuzushi, Computer TV Game | unverified: Computer TV Game's ROM | poor | none needed | none found |

### Second generation (1976 to 1982)

Cartridges with programs begin here. Consoles overlap the first generation.

Hardware:

| No. | Name and maker | First release; regions | Processor | Video | Sound | Memory | Media |
|---|---|---|---|---|---|---|---|
| 10 | Channel F (Fairchild; later Saba, Grandstand, Ingelen) (**done**) | Nov 1976 [W]; US | F8 (3850), 1.79 MHz; PAL 2 MHz | 128x64 frame buffer, 8 colours | 3 fixed tones | 64 bytes and 2K video | cartridges |
| 14 | VideoBrain (Umtech) (**done**) | 1977; US | F8 | UV201 and UV202 | 1 channel | 1K | cartridges |
| 15 | Studio II (RCA) and kin: MPT-02, Apollo 80, Mustang CM-1200, Sheen M1200 (**done**) | Jan 1977 [S]; US; clones 1978 [M] | CDP1802, 1.76 MHz | CDP1861, 64x32; clones CDP1864, colour | beeps | 512 bytes | cartridges |
| 17 | Atari 2600 / VCS (Atari) (**done**) | Sep 1977 [W]; US | 6507, 1.19 MHz | TIA | TIA, 2 channels | 128 bytes (6532) | cartridges, about 30 bank schemes; Supercharger tapes; ARM cartridges |
| 18 | Champion 2711 (Unisonic) (**done**) | 1978 [W] or late 1977 [M]; US | CP1610, 0.89 MHz less stalls | AY-3-8800 GIC | in the GIC | unverified: 256 bytes | unverified: 4 cartridges |
| 19 | Game Machine (VTech), Ventana 4 in 1 (**done**) | 1978, 1979 [M]; Hong Kong, Europe | F8 with 38T56, 2.1 MHz | unverified: TV output by the program | beeps | inside the chip | built in |
| 20 | M-1000 / MP1000 (APF) (**done**) | 1978 [W]; US | 6800, 0.89 MHz | 6847 | 1 bit | 1K | cartridges |
| 21 | VC 4000 family: Interton VC 4000, Radofin 1292 and 1392, Acetronic MPU-1000, Database and about 25 more (**done**) | 1978 [W, S]; Germany, UK, France; MAME says 1976 for the 1292 | 2650A, 0.887 MHz | 2636 PVI | 2636, one voice | 37 bytes in the 2636; some cartridges add RAM | cartridges, two shapes |
| 22 | Visicom COM-100 (Toshiba) (**done**) | 1977 [S, MobyGames] or 1978 [M]; Japan | CDP1802 | CDP1861 with colour | beeps | unverified: 1K | cartridges |
| 23 | Bally Professional Arcade / Astrocade (**done**) | Apr 1978 [S]; US | Z80, 1.79 MHz | Data and Address chips | I/O chip | 4K | cartridges, tape |
| 24 | Odyssey² / Videopac G7000 (Magnavox, Philips); Brazil, Japan later (**done**) | Dec 1978 Europe, Feb 1979 US [W] | 8048, 1.79 MHz (PAL 1.97) | 8244 or 8245 | 24-bit shift register | 64 and 128 bytes | cartridges; The Voice (SP0256) |
| 26 | Microvision (Milton Bradley) (**done**) | Nov 1979 [W]; US | TMS1100 or 8021 in each cartridge, 100 kHz | 16x16 LCD | piezo | 64 bytes in the CPU | cartridges |
| 27 | Super Vision 8000 / TV Jack 8000 (Bandai) (**done**) | Dec 1979 [S]; Japan | Z80 (NEC D780C), 1.79 MHz | S68047 (a 6847 relation) | AY-3-8910 | 1K, 4K video | unverified: 7 cartridges |
| 29 | Intellivision (Mattel); II, INTV; Intellivoice, Keyboard Component, ECS (**done**) | test sales 1979, national Jan 1980 [W]; US | CP1610, 0.89 MHz | AY-3-8900 STIC, 160x96 | AY-3-8914; ECS a second | 352 x 16, 240 and 512 bytes | cartridges; ECS tape |
| 31 | CreatiVision and clones (VTech) (**done**) | 1981 [W]; Hong Kong, Australia, Europe | 6502A, 2 MHz | TMS9929A | SN76489A | 1K, 16K | cartridges |
| 32 | Select-A-Game (Entex) | 1981 [W, M]; US | HD38800 (HMCS40) in each cartridge | 7x16 fluorescent display | piezo | in the CPU | 6 cartridges |
| 34 | Cassette Vision and Jr. (Epoch) (**done**) | 30 Jul 1981 [S]; Japan | uPD777C or 778 in each cartridge | in the same chip, unverified: 75x60 objects | in the same chip | unverified: 32 bytes | unverified: 11 cartridges |
| 35 | Adventure Vision (Entex) | 1982 [W, M]; US | 8048, 11 MHz crystal (0.733 MHz) | 40 LEDs and a spinning mirror, 150x40 | COP411L | 64 bytes and 1K | 4 cartridges |
| 36 | Arcadia 2001 family: Emerson, Leisure Vision, Hanimex, Tele-Fever, Bandai Arcadia, Palladium and about 30 more (**done**) | May 1982 [W]; US; Japan 1983 | 2650, 0.895 MHz | 2637 UVI | 2637, one voice and noise | 512 bytes | cartridges, 4 shapes |
| 37 | ColecoVision (Coleco); Splice Vision, CBS; Atari and Roller controllers (**done**) | Aug 1982 [W]; US | Z80A, 3.58 MHz | TMS9928A | SN76489A | 1K, 16K | cartridges; Super Game Module (homebrew) |
| 38 | Atari 5200 SuperSystem (Atari) (**done**) | Nov 1982 [W]; US | 6502C, 1.79 MHz | ANTIC, GTIA | POKEY | 16K | cartridges |
| 39 | Vectrex (GCE, Milton Bradley); 3D Imager, light pen (**done**) | Nov 1982 [W]; US | 68A09, 1.5 MHz | vector CRT drawn by a DAC and 6522 | AY-3-8912 | 1K | cartridges |

Firmware, documents, software and open source:

| No. | Name | Firmware | Documents | Software to test with | Open source, with its licence |
|---|---|---|---|---|---|
| 10 | Channel F | BIOS SL31253 or SL90025, SL31254: dumped, needed; free replacement: none found | good: veswiki.com | NI, ML; homebrew | MAME GPL-2+; BizHawk MIT; ChannelF_MiSTer GPL-2 text with MIT files |
| 14 | VideoBrain | in Vitrine | in Vitrine | ML | in Vitrine |
| 15 | Studio II | 2K with 5 games: dumped, needed; its own BIOS software | good: the VIP family's manuals | NI, ML; homebrew | MAME BSD-3; StudioII_MiSTer LGPL and MIT headers in part |
| 17 | Atari 2600 / VCS | none | good: 2k6specs, Stella programmer's guide, chips traced | NI, TS, ML; much free homebrew | Stella GPL-2+; MAME a2600 BSD-3, its TIA sound GPL-2+; BizHawk MIT; Gopher2600 GPL-3 |
| 18 | Champion 2711 | 2K word EXEC with games: dumped, needed | partial: MAME source | ML (unichamp) | MAME BSD-3 |
| 19 | Game Machine | inside the chip: dumped, is the game | partial: MAME source | the built-in games | MAME BSD-3 |
| 20 | M-1000 / MP1000 | in Vitrine | in Vitrine | ML | in Vitrine |
| 21 | VC 4000 family | none | good: Signetics data sheets | NI, ML (vc4000, database) | MAME GPL-2+; VC4000_MiSTer GPL-2 text |
| 22 | Visicom COM-100 | 2K: dumped, needed | partial | ML (visicom) | MAME studio2 BSD-3 |
| 23 | Bally Professional Arcade / Astrocade | in Vitrine | in Vitrine | ML | in Vitrine |
| 24 | Odyssey² / Videopac G7000 | 1K in the 8048: dumped, needed; French C52 and Jopac differ | good: G7000 community manuals; patents | NI, ML; homebrew | MAME BSD-3; BizHawk MIT; O2EM Artistic-2.0; Odyssey2_MiSTer GPL-3 |
| 26 | Microvision | none | good: MAME source, Sean Riddle's dumps | ML (microvision) | MAME microvsn; header unchecked |
| 27 | Super Vision 8000 / TV Jack 8000 | none | partial: MAME source | ML (sv8000) | MAME BSD-3; Super_Vision_8000_MiSTer GPL-2 text, mixed headers |
| 29 | Intellivision | EXEC 8K and GROM 2K: dumped, needed; ECS 24K; free replacement: none found | good: jzIntv documents, wiki.intellivision.us (unchecked) | NI, TS, ML; free homebrew | MAME BSD-3; BizHawk MIT; FreeIntv GPL-2+; jzIntv unchecked |
| 31 | CreatiVision and clones | in Vitrine | in Vitrine | NI, ML | in Vitrine |
| 32 | Select-A-Game | none | partial: MAME source | ML (entex_sag) | MAME BSD-3 |
| 34 | Cassette Vision and Jr. | none; the game is the chip's ROM and pattern ROM: dumped | good: oguchi-rd.com's analysis of the chip | TS, ML (cassvisn) | PD777 MIT; MAME BSD-3, marked not working |
| 35 | Adventure Vision | 1K in the 8048 and 512 bytes in the COP411L: dumped, needed | good: MAME source, schematics | NI, ML | MAME BSD-3; AdventureVision_MiSTer BSD-style |
| 36 | Arcadia 2001 family | none | good: Signetics 2637 data sheet | NI, ML (arcadia) | MAME GPL-2+; Arcadia_MiSTer GPL-2 text |
| 37 | ColecoVision | OS7 8K: dumped, needed by most games; free replacement: none found | good: Coleco manuals | NI, ML (coleco, coleco_homebrew); much homebrew | MAME BSD-3; BizHawk MIT; Gearcoleco GPL-3; ares ISC |
| 38 | Atari 5200 SuperSystem | 2K: dumped, needed; free replacement: AltirraOS for the 5200, already in `firmware/atari800/` | good: Altirra Hardware Reference Manual | NI, TS, ML; homebrew | Altirra GPL-2+; ares ISC; MAME atari400 header unchecked |
| 39 | Vectrex | Executive ROM 8K: dumped, needed; unverified: its owner is said to allow free copying | good: Vectrex programmer's manual, service manual | NI, ML; much free homebrew | MAME BSD-3; BizHawk MIT; vecx GPL-3; Vectrex_MiSTer mixed, partly not free |

### Third generation (1983 to 1990)

The Epoch, Casio and Gakken machines sold only in Japan. The video-tape systems are listed because they were sold as game consoles.

Hardware:

| No. | Name and maker | First release; regions | Processor | Video | Sound | Memory | Media |
|---|---|---|---|---|---|---|---|
| 40 | My Vision KH-1000 (Nichibutsu) (**done**) | 1983 [W, M]; Japan | Z80, 3.58 MHz | TMS9918A | AY-3-8910 | 2K, 16K | unverified: 6 cartridges |
| 41 | Pyuuta Jr. (Tomy) (**done**) | 1983 [W]; Japan | TMS9995 | TMS9918A | SN76489A | as the Tutor | cartridges |
| 42 | RX-78 Gundam (Bandai) (**done**) | 1983; Japan | Z80A | six planes | SN76489A | 30K | cartridges, tape |
| 43 | Videopac+ G7400 (Philips), Jopac JO7400 (**done**) | 1983 [W, M]; Europe | 8048, 5.911 MHz crystal | 8245 and EF9340/41 | 8245 | 64 bytes, 128, and character RAM | cartridges, Videopac+ with two layers |
| 44 | Famicom / NES (Nintendo) and its licensed kin: Twin Famicom, Titler, AV (**done**) | 15 Jul 1983 [W]; Japan; US Oct 1985; Europe Sep 1986 | 2A03, 1.79 MHz; PAL 2A07, 1.66 MHz | 2C02 PPU; RGB versions | 2A03; cartridge chips VRC6, VRC7, MMC5, N163, 5B, FDS | 2K and 2K | cartridges, hundreds of boards |
| 45 | Othello Multivision FG-1000, FG-2000 (Tsukuda) (**done**) | 15 Jul 1983 [S]; Japan; FG-2000 1984 | as the SG-1000 | TMS9918A | SN76489A | as the SG-1000 | SG-1000 cartridges |
| 46 | SG-1000, SG-1000 II (Sega) (**done**) | 15 Jul 1983 [W]; Japan | Z80A, 3.58 MHz | TMS9918A | SN76489A | 1K, 16K | cartridges, cards |
| 47 | Compact Vision TV Boy (Gakken) (**done**) | 1983 [W, M]; unverified: Oct; Japan | 6801 (MC6801U4) in each cartridge, 0.895 MHz | 6847 | by the CPU | 2K | 6 cartridges |
| 48 | PV-1000 (Casio) (**done**) | Oct 1983 [W]; Japan | Z80A, 3.58 MHz | NEC D65010G031, 8 colours | 3 square waves in the same chip | 2K | 13 cartridges [W] |
| 49 | Digi Casse (Bandai) | 1984 [S]; Japan; Europe 1986 | in each cartridge | segment LCD in each cartridge | piezo | in the CPU | 8 or 10 cartridges [S disagree] |
| 50 | Super Micro / PVS (Palmtex, HCS) | May 1984 [W]; US | a microcontroller in each cartridge | 32x16 LCD | unverified: piezo | in the CPU | unverified: 3 cartridges |
| 51 | Super Cassette Vision (Epoch; Yeno) (**done**) | 17 Jul 1984 [W]; Japan, then France | uPD7801G, 4 MHz | EPOCH TV-1 | uPD1771C | 128 bytes and 4K video | 30 cartridges |
| 52 | Game Pocket Computer (Epoch) (**done**) | Nov 1984 [W]; Japan | uPD78C06, 6 MHz | 75x64 LCD, unverified: three HD44102-type drivers | piezo | 2K | unverified: 5 cartridges |
| 53 | Bridge Companion (BBC, Heber, Unicard) (**done**) | 1985 [S]; UK | Z80, 3.56 MHz | TMS9129 | none known; collector source says simple sound | unverified: 2K and 16K | cartridges |
| 54 | Halcyon (RDI) | unverified: Jan 1985, a handful sold; US | unverified: Z80 | LaserDisc | LaserDisc, speech | unknown | LaserDisc and program cartridge |
| 55 | Sega Mark III / Master System; Korean and Brazilian models; SMS II, Handy Boy and later (**done**) | 20 Oct 1985 [W]; Japan; US Oct 1986; Europe 1987 | Z80A, 3.58 MHz | 315-5124, 5246: a TMS9918 with mode 4 | SN76489 variant in the VDP; YM2413 in Japan | 8K, 16K | cartridges, cards, 3D glasses |
| 56 | Zemmix CPC-50 to CPG-120 (Daewoo) | 10 Dec 1985 [S]; Korea | Z80A, 3.58 MHz | TMS9918A family; V9938 from 1990 | AY-3-8910 | unverified: 16K up to 128K | MSX cartridges |
| 57 | Dina / Personal Arcade (Bit Corp., Telegames), Pencil II kin (**done**) | 1986 [W] or 1988 [M]; Taiwan, US | Z80, 3.58 MHz | TMS9928A or 315-5124 type | SN76489A | 2K, 16K | ColecoVision and SG-1000 cartridges |
| 58 | Famiclones: Micro Genius, Dendy, Pegasus, Subor, Phantom System, Dynavision and hundreds more | unverified: from about 1986; Dendy 1992, Pegasus 1991 [W]; Asia, Russia, Poland, Brazil | 2A03 copies (UMC UA6527P and others); later NES on a chip | copies of the PPU with other timing; VT02, VT03, VT09, VT32 | 2A03, more on the VT chips | as the NES, or more | Famicom and NES cartridges, built-in games |
| 59 | VideoSmarts, ComputerSmarts, VideoPhone (Connor) | 1986 [S]; US | unknown | video tape | tape sound | unknown | VHS, cartridges |
| 60 | Family Computer Disk System (Nintendo) (**done**) | 1986 [W]; unverified: 21 Feb; Japan | 2C33 disk and sound chip | the Famicom's | adds one wavetable voice | 32K and 8K | Mitsumi Quick Disk, 3 inch case |
| 61 | Atari 7800 ProSystem (Atari) (**done**) | May 1986 [W]; US; Europe 1987 | 6502C "SALLY", 1.79 or 1.19 MHz | MARIA; TIA for 2600 games | TIA; POKEY or YM2151 in cartridges | 4K | cartridges |
| 62 | Action Max (Worlds of Wonder) | 1987 [W, S]; US | HD401010, 4 MHz | the tape's picture; a light sensor and a score display | tape sound | 32 bytes [S] | 5 VHS tapes |
| 63 | Atari XEGS (**done**) | 1987 [W]; US | 6502C | ANTIC, GTIA | POKEY | 64K | cartridges, tape, disk |
| 64 | Video Art (LJN) (**done**) | 1987 [W, M]; US | 6805R2, 3.58 MHz | EF9367 | none | unverified: 32K video | unverified: 9 cartridges |
| 65 | Video Challenger (Takara, Tomy, Bandai) | 1987 [W, S]; Japan, Europe, US | unknown | the tape's picture | tape and gun sound | unknown | VHS tapes |
| 68 | Family Driver / Video Driver (Sega, Tyco) | 1988 [W]; Japan, US | unknown | a toy car on the tape's picture | tape sound | unknown | VHS tapes |
| 69 | Interactive Vision (View-Master Ideal) | 1988 [S] or 1989 [W]; US | unverified: an 8051 relation | overlay on the tape's picture; unverified: TMS9918 family | tape sound, two tracks | unknown | 7 VHS tapes with data in the signal |
| 70 | Socrates (VTech) (**done**) | 1988 [W, M]; US, Europe, with a keyboard | Z80, 3.58 MHz | custom, unverified: 256x228 | custom, plus speech cartridge | 64K and 256K video | cartridges |
| 71 | Terebikko (Bandai), See 'n Say Video Phone (Mattel) | 1988 [S]; Japan, US | unknown | the tape's picture | tones on the tape | unknown | VHS tapes |
| 77 | C64GS (Commodore) (**done**) | 1990 [W]; Europe | 8500 | VIC-II | SID | 64K | cartridges |
| 80 | GX4000 (Amstrad) (**done**) | 1990 [W]; Europe | Z80A, 4 MHz | Amstrad ASIC | AY-3-8912 | 64K | cartridges |

Firmware, documents, software and open source:

| No. | Name | Firmware | Documents | Software to test with | Open source, with its licence |
|---|---|---|---|---|---|
| 40 | My Vision KH-1000 | none | good: standard chips | ML (myvision) | MAME BSD-3; ares ISC; MyVision_MiSTer GPL-2 text |
| 41 | Pyuuta Jr. | in Vitrine | in Vitrine | ML | in Vitrine |
| 42 | RX-78 Gundam | in Vitrine | in Vitrine | ML | in Vitrine |
| 43 | Videopac+ G7400 | 1K G7400 ROM: dumped, needed | good: Thomson data sheet | NI, ML | MAME BSD-3; Odyssey2_MiSTer GPL-3 |
| 44 | Famicom / NES | none | good: nesdev.org; chips traced (emu-russia/breaks, CC0) | NI, TS, ML; much free homebrew; blargg's and other test ROMs. AccuracyCoin is not usable here (section 3) | Mesen2 GPL-3; ares ISC; BizHawk MIT; Nestopia GPL-2+; FCEUX GPL-2+; MAME BSD-3, its APU GPL-2+; NES_MiSTer GPL-3 |
| 45 | Othello Multivision FG-1000, FG-2000 | Othello built in: dumped, needed for that game only | partial: MAME source | SG-1000's; 8 of its own [S] | MAME BSD-3 |
| 46 | SG-1000, SG-1000 II | none | in Vitrine | NI, TS, ML | in Vitrine |
| 47 | Compact Vision TV Boy | none | partial: MAME source | ML (ctvboy) | MAME BSD-3 |
| 48 | PV-1000 | none | partial: MAME source | NI, ML | MAME BSD-3; Casio_PV-1000_MiSTer GPL-2 text |
| 49 | Digi Casse | unverified: not dumped | poor | none found | none found |
| 50 | Super Micro / PVS | not dumped, by the sources found | poor | none dumped [S, 2021] | none found |
| 51 | Super Cassette Vision | 4K in the CPU, 1K font (bad dump in MAME), 512 words in the uPD1771: dumped, needed | partial: MAME source | NI, ML (scv) | MAME BSD-3; SuperCassetteVision_MiSTer GPL-2 text |
| 52 | Game Pocket Computer | 4K: dumped, needed | partial: MAME source; the drivers' data sheets | ML (gamepock) | MAME BSD-3 |
| 53 | Bridge Companion | built-in program: dumped, needed | good: MiSTer author worked from the schematics | ML (bbcbc) | MAME BSD-3; BBCBridgeCompanion_MiSTer GPL-3 |
| 54 | Halcyon | unverified: not dumped | poor | 2 titles | none found |
| 55 | Sega Mark III / Master System | BIOS, many versions: dumped, optional but for built-in games and lockout | good: smspower.org | NI, TS, ML; homebrew; ZEXALL and VDP tests there | MAME BSD-3; BizHawk MIT; Gearsystem GPL-3; ares ISC; Mesen2 GPL-3. Genesis Plus GX: non-commercial |
| 56 | Zemmix CPC-50 to CPG-120 | MSX BIOS, unverified: Korean: dumped; C-BIOS is a free replacement | good: MSX documents | the MSX library | the MSX core in Vitrine |
| 57 | Dina / Personal Arcade | BIOS: dumped, needed | partial: MAME source | the ColecoVision's | MAME BSD-3 |
| 58 | Famiclones | none; Subor's and other keyboards' ROMs are software | partial: nesdev.org on UMC and VRT chips | ML (nes, nes_vt_cart) | MAME BSD-3; Mesen2 GPL-3 (Dendy timing) |
| 59 | VideoSmarts, ComputerSmarts, VideoPhone | unverified: not dumped | poor | partly lost [S] | none found |
| 60 | Family Computer Disk System | 8K BIOS: dumped, needed; free replacement: none found | good: nesdev.org's FDS page | NI, ML (famicom_flop) | as the NES; BizHawk MIT has it |
| 61 | Atari 7800 ProSystem | 4K US, 16K PAL: dumped, optional for homebrew; games signed | good: Atari's guides; MiSTer author's notes | NI, TS, ML; much homebrew | MAME BSD-3; A7800 GPL-2+; ProSystem GPL-2+; Atari7800_MiSTer MIT; BizHawk MIT |
| 62 | Action Max | chip's ROM: unverified | poor | 5 tapes; home-made digital transfers | none found |
| 63 | Atari XEGS | in Vitrine | in Vitrine | ML | in Vitrine |
| 64 | Video Art | 4K in the CPU: dumped, needed | partial: MAME source | ML (videoart) | MAME BSD-3 |
| 65 | Video Challenger | unverified: not dumped | poor | tapes | none found |
| 68 | Family Driver / Video Driver | unverified: not dumped | poor | tapes | none found |
| 69 | Interactive Vision | dumped and analysed by Sean Riddle [S] | partial | all 7 tapes captured as RF [S] | none found |
| 70 | Socrates | 256K: dumped, needed; keyboard controller not dumped | partial: MAME source | ML (socrates) | MAME BSD-3, marked not working |
| 71 | Terebikko | unverified: not dumped | poor | tapes | none found |
| 77 | C64GS | in Vitrine | in Vitrine | ML | in Vitrine |
| 80 | GX4000 | in Vitrine | in Vitrine | TS, ML | in Vitrine |

### Fourth generation (1987 to 1993)

Hardware:

| No. | Name and maker | First release; regions | Processor | Video | Sound | Memory | Media |
|---|---|---|---|---|---|---|---|
| 66 | PC Engine / TurboGrafx-16 (NEC, Hudson); CoreGrafx, Shuttle, GT and TurboExpress, LT, Duo (**done**) | 30 Oct 1987 [W]; Japan; US Aug 1989 | HuC6280, 7.16 or 1.79 MHz | HuC6260, HuC6270 | in the HuC6280, 6 wave channels | 8K, 64K | HuCards, a few bank schemes |
| 72 | Mega Drive / Genesis (Sega) and variants: Mega Jet, Nomad (Oct 1995), Multi-Mega, TeraDrive (**done**) | 29 Oct 1988 [W]; Japan; US Aug 1989; Europe Nov 1990 | 68000, 7.67 MHz; Z80, 3.58 MHz | 315-5313 VDP | YM2612 or YM3438, SN76489 in the VDP | 64K, 64K video, 8K | cartridges; SVP chip (SSP1601) in one |
| 73 | CD-ROM² / TurboGrafx-CD; Super CD-ROM², Arcade Card (**done**) | 1988 [W]; unverified: 4 Dec; Japan; US 1990 | HuC6280; NEC controller for the drive | the console's | adds MSM5205 ADPCM and CD audio | 64K to 256K, 64K ADPCM; Arcade Card 2M | CD-ROM |
| 74 | Game Boy (Nintendo); Pocket, Light (**done**) | 21 Apr 1989 [W]; Japan; US Jul 1989; Europe Sep 1990 | SM83 (LR35902), 4.19 MHz | in the same chip, 160x144, 4 greys | 4 channels in the same chip | 8K, 8K | cartridges: MBC1 to 7, HuC1 and 3, MMM01, camera, printer |
| 75 | Atari Lynx (Epyx, Atari); Lynx II (**done**) | unverified: 1 Sep 1989; Oct 1989 [W]; US | 65SC02, 4 MHz | Suzy blitter and Mikey, 160x102 | 4 channels in Mikey | 64K | cards, serial address; ComLynx |
| 76 | SuperGrafx (NEC) (**done**) | 8 Dec 1989 [W]; Japan | HuC6280 | two HuC6270, HuC6202 | as the PC Engine | 32K, 128K | unverified: 5 HuCards of its own |
| 78 | Gamate (Bit Corp.) | 1990 [W, M]; Taiwan, Europe | 6502 core (UMC), 2.2 MHz | 160x152 LCD, 4 greys | AY-3-8910 type | 1K, video 16K | cards |
| 79 | Game Master / Systema 2000 (Hartung) (**done**) | 1990 [S, M]; Hong Kong, Germany, UK | uPD78C11, 12 MHz crystal | 64x64 LCD, unverified: two SED1520-type drivers | piezo | unverified: 2K | cartridges |
| 81 | Neo Geo AES (SNK); the MVS arcade boards share it (**done**) | unverified: 26 Apr 1990 rental, Jul 1991 sale; W says 18 Jun 1991; Japan | 68000, 12 MHz; Z80, 4 MHz | LSPC2 and NEO-B1, all sprites | YM2610 | 64K, 68K video, 2K | cartridges to 100 MB; encrypted late ones (CMC, SMA, PVC) |
| 82 | Game Gear (Sega) (**done**) | 6 Oct 1990 [W]; Japan; US, Europe Apr 1991 | Z80A, 3.58 MHz | Master System VDP, 4096 colours, 160x144 | SN76489, stereo | 8K, 16K | cartridges |
| 83 | Super Famicom / Super NES (Nintendo) (**done**) | 21 Nov 1990 [W]; Japan; US Aug 1991; Europe Apr 1992 | 5A22 (65C816), 3.58 MHz | S-PPU1 and 2 | SPC700 and S-DSP | 128K, 64K, 64K | cartridges: LoROM, HiROM, SuperFX, SA-1, DSP-1 to 4, CX4, S-DD1, SPC7110, OBC1, ST010, 011, 018 |
| 85 | CDTV (Commodore) (**done**) | 1991 [W]; US, Europe | 68000 | OCS | Paula, CD | 1M | CD-ROM |
| 86 | CD-i (Philips; also Sony, LG, Bang & Olufsen) (**done**) | professional players 1990 to 1991, retail 3 Dec 1991 [W]; US; Europe Jul 1992 | SCC68070, 15.5 MHz; slave and servo 68HC05 | SCC66470 or MCD212; MPEG-1 cartridge (VMPEG, IMPEG) | CDIC or CIAP ADPCM, MCD221 | 1M, NVRAM 8K or 32K | CD-ROM, CD-i form 2, Video CD |
| 87 | Mega-CD / Sega CD; WonderMega, X'Eye, Multi-Mega (**done**) | 12 Dec 1991 [W]; Japan; US Oct 1992; Europe Apr 1993 | 68000, 12.5 MHz, beside the console's | 315-5548 ASIC, scaling and rotation | RF5C164, CD audio | 512K, 256K, 64K, 8K | CD-ROM; backup RAM cartridge |
| 88 | Supervision (Watara; QuickShot, Hartung) | 1992 [W, M]; Taiwan, US, Europe | 65C02, 4 MHz | 160x160 LCD, 4 greys | 2 tones, noise, DMA | 8K, 8K | cartridges; TV Link |
| 89 | VIS (Tandy, Memorex) (**done**) | 1992 [W]; US | 80286, 12.5 MHz | Tandy's own VGA for the television, 256K | YMF262, DAC | 1M | CD-ROM |
| 90 | Picno, Picno 2 (Konami) | Oct 1992 [S]; Japan; Picno 2 1993 | H8/532, 20 MHz (MAME's guess) | unverified: Konami custom | unverified | unknown | cards |
| 91 | Mega Duck / Cougar Boy (Welback) (**done**) | 1993 [W, M]; Netherlands, Germany, France, Brazil | SM83, 4.19 MHz | the Game Boy's, registers in another order | the Game Boy's, likewise | 8K, 8K | cartridges |

Firmware, documents, software and open source:

| No. | Name | Firmware | Documents | Software to test with | Open source, with its licence |
|---|---|---|---|---|---|
| 66 | PC Engine / TurboGrafx-16 | none | good: community chip notes; MAME's chip files | NI, ML (pce, tg16); homebrew | Mesen2 GPL-3; ares ISC; BizHawk MIT; Geargrafx GPL-3; Mednafen GPL-2+; MAME BSD-3 |
| 72 | Mega Drive / Genesis | TMSS 2K on later models: dumped, not needed | good: Sega's manuals, plutiedev.com; chips traced (Nuked-MD) | NI, TS, ML; much homebrew, 240p suite, community VDP tests | ares ISC; Nuked-MD GPL-2+; jgenesis GPL-3; MAME BSD-3; Genesis_MiSTer GPL-3. Genesis Plus GX, PicoDrive: non-commercial |
| 73 | CD-ROM² / TurboGrafx-CD | System Card 1.0 to 3.0, 256K: dumped, needed; free replacement: none found | good | RD, ML (pcecd) | as the PC Engine |
| 74 | Game Boy | 256 byte boot ROM: dumped, not needed; free replacement: SameBoy's, MIT | good: Pan Docs | NI, TS, ML; much homebrew; mooneye MIT, SameSuite MIT, dmg-acid2 MIT | SameBoy MIT; Mesen2 GPL-3; BizHawk MIT; ares ISC; Gearboy GPL-3. Gambatte and GBE+: GPL-2 only |
| 75 | Atari Lynx | 512 byte boot ROM: dumped (MAME marks its dumps bad; unverified), needed to decrypt the loader unless replaced; unverified: free replacements exist | good: Epyx documents at monlynx.de | NI, TS, ML; homebrew | MAME GPL-2+; Gearlynx GPL-3; Mednafen's, from Handy: zlib-style, unchecked; AtariLynx_MiSTer GPL-2 text |
| 76 | SuperGrafx | none | good | NI, ML (sgx) | as the PC Engine |
| 78 | Gamate | 4K BIOS, two versions: dumped, needed | partial: MAME source, taizou's notes | ML (gamate) | MAME driver GPL-2+, video BSD-3; Gamate_MiSTer GPL-2 text |
| 79 | Game Master / Systema 2000 | 4K in the CPU: dumped, needed | partial: MAME source | NI, ML (gmaster) | MAME GPL-2+ |
| 81 | Neo Geo AES | 128K BIOS and LO ROM: dumped, needed; free replacement: ngdevkit's nullbios, LGPL-3 | good: wiki.neogeodev.org | ML (neogeo), MAME sets; not NI; homebrew through ngdevkit | MAME BSD-3; Geolith BSD-3; ares ISC; NeoGeo_MiSTer GPL-3+ in most files. FBNeo: non-commercial |
| 82 | Game Gear | 1K on some models: dumped, not needed | good: smspower.org | NI, TS, ML; homebrew | as the Master System |
| 83 | Super Famicom / Super NES | none in the console (64 byte IPL inside the SPC700: known); DSP and ST chips' program ROMs: dumped, needed | good: Fullsnes, snes.nesdev.org | NI, TS, ML; homebrew; gilyon's tests MIT, PeterLemon's tests (no licence file found) | ares ISC; bsnes GPL-3 with ISC parts; Mesen2 GPL-3; MAME driver BSD-3, PPU and SuperFX GPL-2+, S-DSP LGPL-2.1+; SNES_MiSTer GPL-3. Snes9x: non-commercial |
| 85 | CDTV | in Vitrine | in Vitrine | RD, ML | in Vitrine |
| 86 | CD-i | 512K CD-RTOS, a different one for each board: dumped, needed; controllers' ROMs dumped too | good: Green Book, chip data sheets | RD, ML (cdi) | MAME BSD-3; CDi_MiSTer GPL-3; CeDImu: no licence file found |
| 87 | Mega-CD / Sega CD | 128K BIOS by region and model: dumped, needed; free replacement: none found | good: Sega's manuals; unverified: Mega-CD test ROMs by its community | RD, ML (megacd) | ares ISC; MegaCD_MiSTer GPL-3; MAME BSD-3; jgenesis GPL-3. Genesis Plus GX: non-commercial |
| 88 | Supervision | none | partial: MAME source, community notes | NI, ML (svision) | MAME GPL-2+; Potator public domain; SuperVision_MiSTer GPL-2 text |
| 89 | VIS | 1M ROM with Modular Windows: dumped, needed | partial: standard PC parts | ML (vis); about 71 titles [W] | MAME BSD-3 |
| 90 | Picno, Picno 2 | 32K in the CPU, 512K mask ROM: dumped, needed | poor | NI, ML (picno) | MAME BSD-3, a skeleton |
| 91 | Mega Duck / Cougar Boy | none, except the Super QuiQue laptop's | good through Pan Docs and MAME | ML (megaduck) | MAME BSD-3; SameBoy MIT needs changes |

### Fifth generation (1993 to 1999)

Hardware:

| No. | Name and maker | First release; regions | Processor | Video | Sound | Memory | Media |
|---|---|---|---|---|---|---|---|
| 92 | FM Towns Marty (Fujitsu) (**done**) | 20 Feb 1993 [W]; Japan | 80386SX | FM Towns | YM3438, RF5C68 | 2M | CD, floppy |
| 93 | Pico (Sega; Majesco); Korean and Chinese models (**done**) | Jun 1993 [W]; Japan; US Nov 1994 | 68000, 7.67 MHz | the Mega Drive's | SN76489, uPD7759 | 64K, 64K | Storyware books with cartridge and pen |
| 94 | LaserActive (Pioneer), Sega and NEC PACs (**done**, in `megadrive` and `pcengine`) | 1993 [W]; unverified: 20 Aug; Japan, US | the PAC's: Mega Drive with Mega-CD, or PC Engine | LaserDisc picture under the console's | the console's, disc sound | the PAC's | LaserDisc, CD, cartridges, HuCards |
| 95 | Amiga CD32 (Commodore) (**done**) | 17 Sep 1993 [W]; Europe | 68EC020 | AGA, Akiko | Paula, CD | 2M | CD-ROM |
| 96 | 3DO Interactive Multiplayer (Panasonic, GoldStar, Sanyo) (**done**) | 4 Oct 1993 [W]; US; Japan Mar 1994 | ARM60, 12.5 MHz | Madam cel engine, Clio, Amy | DSPP | 2M, 1M video, 32K NVRAM | CD-ROM, Opera file system |
| 97 | Jaguar (Atari) (**done**) | 23 Nov 1993 [W]; US; Europe Jun 1994 | 68000, 13.3 MHz; Tom's GPU and Jerry's DSP, 26.6 MHz | Tom: object processor, blitter | Jerry | 2M | cartridges |
| 98 | Copera, Mixt Book Player (Yamaha) (**done**) | Dec 1993 [S]; Japan | 68000 | as the Pico | adds Yamaha FM and PCM, MIDI, microphone: YMZ263B, YMF262, two YM7128 [M] | as the Pico | own cartridges and Pico's |
| 99 | Super Game Boy (Nintendo); SGB2 1998 (**done**, in `snes`) | 1994 [W]; unverified: 14 Jun; Japan | SM83 beside the SNES | the SNES's, with borders and palettes | the Game Boy's | the Game Boy's | Game Boy cartridges |
| 100 | Neo Geo CD, CDZ (SNK) (**done**) | unverified: 9 Sep 1994; Japan, Europe, US | the AES's | the AES's | the AES's, CD audio | 7M | CD-ROM |
| 101 | Playdia (Bandai) | 23 Sep 1994 [W]; Japan | TMP87C800F, 8 MHz; uPD78214 | Asahi Kasei AK8000 decoder | in the AK8000 | unknown | CD-ROM (own video coding) |
| 102 | 32X (Sega) (**done**, in `megadrive`) | 21 Nov 1994 [W]; US; Japan Dec 1994 | two SH-2, 23 MHz | 32X VDP, two frame buffers | 10-bit PWM | 256K, 256K | cartridges; CD 32X |
| 103 | CPS Changer / Power System (Capcom) (**done**) | Nov 1994 [S]; Japan, few in US | 68000, 10 or 12 MHz; Z80 | CPS-A and CPS-B | YM2151, MSM6295; QSound in later games | 64K, 192K | 11 cartridges [S] |
| 104 | Saturn (Sega; Hitachi, Victor) (**done**) | 22 Nov 1994 [W]; Japan; US May 1995; Europe Jul 1995 | two SH-2, 28.6 MHz; SH-1; 68EC000, 11.3 MHz; SCU DSP | VDP1, VDP2 | SCSP with a DSP | 2M, 1.5M, 512K; RAM cartridges | CD-ROM; ROM cartridges |
| 105 | PC-FX (NEC) (**done**) | 23 Dec 1994 [W]; Japan | V810, 21.475 MHz | HuC6261, two HuC6270, HuC6272 KING, HuC6271 motion JPEG | HuC6230: 6 waves, ADPCM, CD | 2M, 1.25M | CD-ROM |
| 106 | PlayStation (Sony); PS one | 3 Dec 1994 [W]; Japan; US, Europe Sep 1995 | R3000A type, 33.87 MHz, GTE, MDEC | GPU, integer rasteriser | SPU, 24 ADPCM voices, reverb | 2M, 1M, 512K | CD-ROM; memory cards |
| 107 | R-Zone (Tiger); SuperScreen, X.P.G. (**done**) | 1995 [S]; US | in each cartridge | segment LCD in each cartridge, red reflection | piezo | in the CPU | cartridges |
| 108 | Design Master Denshi Mangajuku (Bandai) (**done**) | 3 Mar 1995 [S]; Japan | H8/328, 8 MHz | touch LCD | unverified: piezo | unknown | game and design cartridges |
| 109 | Satellaview (Nintendo) (**done**, in `snes`) | 1995 [W]; unverified: 23 Apr; Japan | the SNES's | the SNES's | the SNES's, broadcast sound | 512K, flash packs | 8M flash packs, satellite data |
| 110 | Virtual Boy (Nintendo) (**done**) | 21 Jul 1995 [W]; Japan; US Aug 1995 | V810, 20 MHz | VIP, 384x224 red, two eyes | VSU, 6 channels | 64K, 128K and more | cartridges |
| 111 | Jaguar CD (Atari) (**done**, in `jaguar`) | 1995 [W]; unverified: Sep; US | the Jaguar's, Butch chip | as the Jaguar | CD audio | as the Jaguar | CD, own multi-session format |
| 112 | Loopy (Casio) (**done**) | 19 Oct 1995 [W]; Japan | SH-1 (SH7021), 16 MHz | custom, sprites and bitmaps, seal printer | uPD937 synthesiser | 512K | 11 cartridges [W] |
| 113 | Super A'Can (Funtech, UMC) (**done**) | 25 Oct 1995 [W, S]; Taiwan | 68000, 10.7 MHz; 6502 type | UM6618 | UM6619, 16 channels | 64K, 128K | 12 cartridges [S] |
| 114 | Sawatte Pico (Sega) | unverified: 1996 [M with a question mark]; Japan | unknown | unknown | unknown | unknown | cartridge books |
| 115 | Pippin @WORLD, Atmark (Apple, Bandai, Katz) (**done**) | 1996 [W, M]; unverified: 28 Mar; Japan; US Sep 1996 | PowerPC 603, 66 MHz | Taos, Valkyrie type | Awacs type, 16 bit | 6M | CD-ROM, signed |
| 116 | Nintendo 64 (Nintendo) | 23 Jun 1996 [W]; Japan; US Sep 1996; Europe Mar 1997 | VR4300, 93.75 MHz; RSP, 62.5 MHz | RDP | by the RSP, a DAC | 4M, 8M with the pack | cartridges to 64M; five copy-protection chips |
| 117 | Sufami Turbo (Bandai) (**done**, in `snes`) | unverified: Aug 1996; Japan | the SNES's | the SNES's | the SNES's | the SNES's | two small cartridges |
| 118 | Game.com (Tiger); Pocket, Pocket Pro (**done**) | 12 Sep 1997 [W]; US | SM8521 (SM8500), 5.5 or 10 MHz (sources differ) | 200x160 LCD, 4 greys | 2 waves, noise, PCM | 1K, 8K and video | two card slots, modem |
| 119 | Dreamcast VMU (Sega) (**done**) | 1998 [W]; unverified: 30 Jul; Japan | LC86K87 (LC8670), 32 kHz to 6 MHz | 48x32 LCD | piezo | 512 bytes, 128K flash | downloads from games |
| 120 | Game Boy Color (Nintendo) (**done**) | 21 Oct 1998 [W]; Japan; US, Europe Nov 1998 | SM83, 4.19 or 8.39 MHz | adds palettes, banks, DMA | as the Game Boy | 32K, 16K | cartridges; infrared |
| 121 | Neo Geo Pocket; Color (Mar 1999) (SNK) (**done**) | 28 Oct 1998 [W]; Japan; Color in US Aug 1999 | TLCS-900/H (TMP95C061), 6.144 MHz; Z80, 3.07 MHz | K1GE, K2GE | T6W28 (an SN76489 pair), DAC | 12K, 4K | flash cartridges |
| 123 | PocketStation (Sony) | 1999 [M]; unverified: 23 Jan; Japan | ARM7TDMI, to 8 MHz | 32x32 LCD | DAC | 2K, 128K flash | downloads from games |
| 124 | WonderSwan (Bandai); Color (Dec 2000), SwanCrystal (Jul 2002) (**done**) | 4 Mar 1999 [W]; Japan | V30MZ, 3.07 MHz | 224x144 LCD, 16 greys; Color 4096 colours | 4 waves, voice DMA | 16K; Color 64K | cartridges, RTC; WonderWitch |
| 125 | Nintendo 64DD | 1999 [W]; unverified: 1 Dec; Japan | the N64's; a 4-bit controller | the N64's | the N64's | with 8M | 64M magnetic disks |

Firmware, documents, software and open source:

| No. | Name | Firmware | Documents | Software to test with | Open source, with its licence |
|---|---|---|---|---|---|
| 92 | FM Towns Marty | in Vitrine | in Vitrine | RD, ML | in Vitrine |
| 93 | Pico | none | good: segaretro.org | NI, TS, ML (pico) | MAME BSD-3; PicoDrive: non-commercial |
| 94 | LaserActive | PAC BIOS: dumped, needed; one Japanese dump in circulation is bad [S] | partial: ares source | discs being captured; very large files | ares ISC (Mega LD from v146, Aug 2025; LD-ROM² after) |
| 95 | Amiga CD32 | in Vitrine | in Vitrine | RD, ML | in Vitrine |
| 96 | 3DO Interactive Multiplayer | 1M BIOS by model: dumped, needed; free replacement: none found | good: 3DO developer documents; trapexit's portfolio_os (no licence file found) | RD, ML (3do) | MAME BSD-3, mostly marked not working; 3DO_MiSTer: no licence file. Opera and FreeDO: commercial use forbidden |
| 97 | Jaguar | 128K: dumped, needed for its start and encryption check; can be passed over | good: Atari's developer manual; unverified: netlists of the chips published | NI, TS, ML; homebrew | MAME BSD-3, works for part of the library; Virtual Jaguar GPL-3; Jaguar_MiSTer GPL-2 text |
| 98 | Copera, Mixt Book Player | none | poor: its registers were read from its cartridges ([pico.md](pico.md)) | ML (copera), nine titles | MAME, without its sound chips |
| 99 | Super Game Boy | SNES program ROM and 256 byte boot ROM: dumped, needed | good: Pan Docs | NI | SameBoy MIT; bsnes GPL-3; ares ISC; Mesen2 GPL-3; SGB_MiSTer GPL-3 |
| 100 | Neo Geo CD, CDZ | 512K BIOS by model: dumped, needed | good: neogeodev wiki | RD, ML (neocd) | MAME BSD-3; neocd_libretro LGPL-3; ares ISC (its ng folder; CD support unchecked) |
| 101 | Playdia | both controllers' ROMs: dump unverified | poor | unverified: about 33 titles; not in the Redump copy seen | PlaydiaEmu, high level, incomplete [S]; licence unchecked |
| 102 | 32X | three small boot ROMs: dumped, needed; can be replaced by simple code | good: Sega's 32X manual | NI, TS, ML (32x) | ares ISC; jgenesis GPL-3; MAME BSD-3, marked not working in part; S32X_MiSTer mostly GPL-3+ headers. PicoDrive: non-commercial |
| 103 | CPS Changer / Power System | none | good: MAME, CPS-1 schematics | MAME arcade sets of the same games (its own lists: none seen) | MAME BSD-3; jtcores GPL-3. FBNeo: non-commercial |
| 104 | Saturn | 512K BIOS by region: dumped, needed; Yabause has a high-level substitute | good: Sega's manuals | RD, ML (saturn, sat_cart); homebrew | Ymir GPL-3; Mednafen GPL-2+; Yabause GPL-2+; MAME LGPL-2.1+ and BSD-3; ares ISC (saturn folder, state unchecked); Saturn_MiSTer: no licence file |
| 105 | PC-FX | 1M BIOS: dumped, needed | partial: daifukkat.su's notes, Mednafen source | RD, ML (pcfx); some homebrew | Mednafen GPL-2+; MAME BSD-3, marked not working; PCFX_MiSTer mixed headers |
| 106 | PlayStation | 512K BIOS: dumped; free replacement: OpenBIOS, MIT | good: psx-spx | RD, ML (psx); homebrew; ps1-tests MIT | ares ISC; Mednafen GPL-2+; PCSX-Redux GPL-2+; SwanStation GPL-3; MAME GPL-2+ driver. DuckStation: CC BY-NC-ND |
| 107 | R-Zone | each cartridge's chip: 3 in MAME | partial | ML: none; 3 games as MAME machines | MAME rzone BSD-3 |
| 108 | Design Master Denshi Mangajuku | 24K in the CPU: dumped, needed | poor | ML (bdesignm) | MAME BSD-3, marked not working |
| 109 | Satellaview | 1M BS-X cartridge: dumped, needed | good: Fullsnes | NI, ML (snes_bspack); broadcasts end 2000, only what packs kept | bsnes GPL-3; ares ISC; Mesen2 GPL-3 |
| 110 | Virtual Boy | none | good: planetvb.com | NI, ML (vboy); homebrew | Mednafen GPL-2+; MAME LGPL-2.1+, marked not working; VirtualBoy_MiSTer GPL-2 text |
| 111 | Jaguar CD | 256K: dumped, needed | partial | RD; unverified: about 13 titles | MAME jaguar_butch BSD-3; unverified: support elsewhere partial |
| 112 | Loopy | 32K in the CPU, 512K sound ROM: dumped, needed | partial: LoopyMSE source | NI, ML (casloopy) | LoopyMSE GPL-3; MAME BSD-3; Loopy_MiSTer GPL-2 text |
| 113 | Super A'Can | internal ROMs, 4K, 8K and 8K: dumped, needed | partial: MAME source | NI, ML (supracan) | MAME BSD-3; SuperACan_MiSTer GPL-2 text |
| 114 | Sawatte Pico | none needed: the 6502's program is on the cartridge (11 here) | poor: the sound chip at 80h to 9Fh, all that this toy without a screen has, is unknown, so it waits | ML (sawatte) | MAME BSD-3 (`sega/sega_sawatte.cpp`), silent |
| 115 | Pippin @WORLD, Atmark | 4M ROM, several versions: dumped, needed | partial: Mac documents | ML (pippin, pippin_flop); RD coverage unchecked | MAME BSD-3 |
| 116 | Nintendo 64 | PIF ROM 2K: dumped; can be replaced by simple code | good: n64brew.dev; RDP known to the bit through angrylion | NI, ML (n64); homebrew by libdragon; n64-systemtest MIT, PeterLemon's tests public domain | ares ISC; gopher64 GPL-3; mupen64plus GPL-2+; parallel-rdp MIT; MAME BSD-3; N64_MiSTer GPL-3. Angrylion Plus: mixed, MAME licence in part, unchecked |
| 117 | Sufami Turbo | 256K BIOS cartridge: dumped, needed | good: Fullsnes | NI, ML (snes_strom) | bsnes GPL-3; ares ISC; MAME BSD-3 |
| 118 | Game.com | 4K and 256K: dumped, needed | partial: Sharp data sheet, MAME source | NI, ML (gamecom) | MAME BSD-3; GameCom_MiSTer GPL-2 text |
| 119 | Dreamcast VMU | 64K BIOS: dumped; simulated by some | good: Sanyo's and Sega's manuals | ML (svmu); free homebrew | MAME BSD-3, marked not working |
| 120 | Game Boy Color | 2K boot ROM: dumped, optional; free replacement: SameBoy's, MIT | good: Pan Docs | NI, TS, ML; homebrew; cgb-acid2 MIT | as the Game Boy |
| 121 | Neo Geo Pocket | 64K BIOS: dumped, needed; Mednafen has a high-level one | good: SNK's SDK notes, MAME | NI, ML (ngp, ngpc); homebrew | MAME BSD-3; ares ISC; Mednafen GPL-2+; NGPC_MiSTer: LICENSE is GPL-2 text |
| 123 | PocketStation | 16K: dumped, needed | good: psx-spx | programs within PlayStation games | MAME BSD-3; PocketStation_MiSTer GPL-2 text, some SPDX headers |
| 124 | WonderSwan | 4K or 8K boot ROM: dumped, optional; free replacements: unverified | good: ws.nesdev.org | NI, ML; homebrew (Wonderful toolchain); asie's ws-test-suite MIT | ares ISC; Mesen2 GPL-3; Mednafen GPL-2+ headers; MAME BSD-3; WonderSwan_MiSTer GPL-2 text |
| 125 | Nintendo 64DD | 4M IPL: dumped, needed | good: n64brew.dev | NI, ML (n64dd); unverified: 10 disks | ares ISC; mupen64plus GPL-2+ |

### Sixth generation (1998 to 2004)

Hardware:

| No. | Name and maker | First release; regions | Processor | Video | Sound | Memory | Media |
|---|---|---|---|---|---|---|---|
| 122 | Dreamcast (Sega) | 27 Nov 1998 [W]; Japan; US, Europe Sep 1999 | SH-4, 200 MHz | PowerVR2 CLX2, 100 MHz | AICA with ARM7, 64 voices | 16M, 8M, 2M | GD-ROM; MIL-CD |
| 126 | e-kara, e-pitch, Popira and TV games on XaviX (Takara, Hasbro, SSD) | 2000 [S]; Japan; US 2001 | XaviX, a 6502 with extensions, 21.5 MHz | XaviX sprites and tiles | XaviX PCM | in the chip | song cartridges; most others built in |
| 127 | Pixter (Fisher-Price, Mattel); Color (2003), Multi-Media (2005) | 2000 [S]; US | first model unverified; Color, Multi-Media: ARM720T (LH79524), 76 MHz in MAME | 80x80 mono; unverified: 160x160 colour | unverified | unknown | cartridges, not alike between models |
| 128 | Pocket Challenge V1, V2 (Benesse) | V2: 2000 or 2002 [S disagree], 2002 [M]; unverified: V1's date; Japan | V2: V30MZ | V2: the WonderSwan's | V2: the WonderSwan's | as the WonderSwan | cartridges |
| 129 | PlayStation 2 (Sony); PSX recorder (2003) | 4 Mar 2000 [W]; Japan; US Oct 2000; Europe Nov 2000 | Emotion Engine R5900, 294 MHz, two vector units; IOP R3000, 36.9 MHz | Graphics Synthesizer, 147 MHz, 4M | SPU2, 48 voices | 32M, 2M, 2M | CD, DVD to 8.5 GB; memory cards signed; hard disk |
| 130 | Cybiko, Cybiko Xtreme | Apr 2000 [W]; US | H8S/2241, 11 MHz; Xtreme H8S/2323, 18 MHz; AT90S2313 | 160x100 LCD | piezo or DAC | 256K, 1.5M | downloads to flash |
| 131 | Nuon DVD players (VM Labs; Samsung, Toshiba, RCA) | Jul 2000 [S]; US | Aries, 4 MPE VLIW cores, unverified: 108 MHz | by program | by program | unverified: 32M | DVD, CD-R on some |
| 132 | LeapPad books and iQuest, Turbo Extreme and other LeapFrog learning books | unverified: 1999; 2001 [M]; US | 8032 type, 9.6 MHz (LeapPad) | none: printed books and a pen; small LCDs on some | speech and samples | in the chip | cartridges |
| 133 | P/ECE (Aquaplus) | 2001 [W, S]; Japan | Epson S1C33209, unverified: 24 MHz | 128x88 LCD, unverified: 4 greys | PWM | unverified: 256K | downloads to 512K or 2M flash |
| 134 | Game Boy Advance (Nintendo); SP, Micro (**done**); e-Reader, Game Boy Player | 21 Mar 2001 [W]; Japan; US, Europe Jun 2001 | ARM7TDMI, 16.78 MHz; SM83 | in the same chip, 240x160 | 2 PCM channels and the Game Boy's | 32K, 256K, 96K | cartridges, SRAM, flash, EEPROM, RTC, sensors |
| 135 | GameCube (Nintendo); Panasonic Q; Triforce boards | 14 Sep 2001 [W]; Japan; US Nov 2001; Europe May 2002 | PowerPC Gekko, 486 MHz | Flipper, 162 MHz | DSP, 81 MHz, 64 voices | 24M, 16M, 3M | 1.5 GB discs; memory cards |
| 136 | GP32 (Game Park) | 23 Nov 2001 [W]; Korea; Europe 2004 | S3C2400 (ARM920T), to 133 MHz | in the chip, 320x240 | DAC | 8M | SmartMedia, commercial games encrypted to a unit or card |
| 137 | Pokémon mini (Nintendo) | 16 Nov 2001 [W]; US; Japan Dec 2001 | S1C88, 4 MHz | 96x64 LCD | 1 channel | 4K | 10 cartridges [W], infrared, shake sensor |
| 138 | Xbox (Microsoft) | 15 Nov 2001 [W]; US; Japan Feb 2002; Europe Mar 2002 | Pentium III type, 733 MHz | Nvidia NV2A, 233 MHz | MCPX, 256 voices | 64M | DVD, own format; 8 GB hard disk, locked |
| 139 | GameKing (Timetop); II, III (2005) | 2003 or Sep 2004 [S disagree]; China | 65C02 type (ST2204), 6 MHz | 48x32 LCD; III colour | 2 to 4 channels | in the chip | cartridges, built-in games |
| 140 | Leapster (LeapFrog); L-Max, TV (2005), Leapster2 (2008) | 7 Oct 2003 [W]; US | ARCtangent-A5, 96 MHz | 160x160, Flash player in ROM | in the chip | 2M | cartridges |
| 141 | N-Gage; QD (Nokia) | 7 Oct 2003 [W]; worldwide | ARM920T, 104 MHz | 176x208 phone screen | software | 16M in all [W]; unverified: 3.4M free | MMC cards |
| 142 | iQue Player (Nintendo, iQue) | 18 Nov 2003 [W]; China | the N64's, unverified: 140.6 MHz | the N64's | the N64's | unverified: 16M | 64M flash card, games signed and encrypted for the unit |
| 143 | Zodiac (Tapwave) | 1 Nov 2003 [W]; US | i.MX1 ARM9, 200 MHz | ATI Imageon W4200 | software, unverified: Yamaha chip | 32M or 128M | MMC, SD |
| 144 | Buzztime Home Trivia, Smart Cycle (2007), Jakks GameKey, Story Reader TV and other TV toys with cartridges | 2004 on [M]; US | Elan 6502 types, Sunplus unSP, XaviX, GeneralPlus | in the chip | in the chip | in the chip | cartridges |
| 145 | InteracTV (Fisher-Price), VideoNow Color and XP, DVD games, Hasbro ION (2005) | unverified: 2004; VideoNow XP 2005 [S]; ION announced Feb 2005 for autumn [S]; US | various DVD and disc players | video from disc | disc | unknown | DVD, 85 mm discs, CDs |
| 147 | V.Smile (VTech); Pocket, Motion (2007), Cyber Pocket, PC Pal | 4 Aug 2004 [W]; US, Europe | SPG200 series (unSP), 27 MHz | in the chip, tiles and sprites, 320x240 | 16 PCM channels | unverified: 10K words | cartridges |
| 148 | XaviXPORT (SSD) | Aug 2004 [S]; US; Europe later | SuperXaviX or XaviX in each cartridge | in the cartridge's chip | the same | in the chip | cartridges with their own chip; sports controllers |
| 149 | Juice Box (Mattel) | 17 Oct 2004 [S]; US | S3C44B0X (ARM7), 66 MHz | 240x160 LCD | DAC | 2M | cartridges, mostly video |

Firmware, documents, software and open source:

| No. | Name | Firmware | Documents | Software to test with | Open source, with its licence |
|---|---|---|---|---|---|
| 122 | Dreamcast | 2M BIOS and 128K flash: dumped, needed; Flycast has a high-level one | good: dreamcast.wiki, Sega's manuals | RD, ML (dc); much homebrew with KallistiOS | Flycast GPL-2+; reicast BSD-3; MAME LGPL-2.1+ and BSD-3, marked not working |
| 126 | e-kara, e-pitch, Popira and TV games on XaviX | in each toy: about 100 dumped | partial: MAME source | ML (ekara and about 15 more) | MAME BSD-3 |
| 127 | Pixter | Multi-Media 4M and 8K: dumped, needed; unverified: the others | partial: a 2020s reverse engineering of the Color [S] | ML (pixter_cart) | MAME pixtermu BSD-3, marked not working |
| 128 | Pocket Challenge V1, V2 | 4K: MAME uses the WonderSwan's | partial | NI (V2), ML (pockchalv2, pockchalw) | MAME BSD-3; Mednafen GPL-2+ |
| 129 | PlayStation 2 | 4M BIOS: dumped, needed; free replacement: none complete found | good: ps2tek, Sony's manuals | RD; homebrew with ps2dev; ps2autotests ISC-style | PCSX2 GPL-3+; Play! BSD-2; DobieStation GPL-3; MAME BSD-3, marked not working |
| 130 | Cybiko, Cybiko Xtreme | 32K boot ROM and flash CyOS: dumped, needed | partial: SDK, MAME source | programs archived by its community; ML: none seen | MAME BSD-3 |
| 131 | Nuon DVD players | player firmware: dumps unverified; not needed by Nuance's high-level system calls | partial: VM Labs' SDK | ML (nuon); unverified: 8 games; homebrew | Nuance: first author's code not free, later changes BSD-3 |
| 132 | LeapPad books and iQuest, Turbo Extreme and other LeapFrog learning books | 1M and an undumped inner ROM (LeapPad) | poor | ML (six lists) | MAME BSD-3, all marked not working |
| 133 | P/ECE | unverified: flash with its kernel: freely offered by its maker | good in Japanese: Epson manuals, unverified: SDK | much free Japanese homebrew | MAME BSD-3, a skeleton |
| 134 | Game Boy Advance | 16K BIOS: dumped; free replacement: Cult of GBA, MIT | good: GBATEK | NI, TS, ML; homebrew; gba-tests MIT, mGBA suite MIT | mGBA MPL-2.0; NanoBoyAdvance GPL-3; Mesen2 GPL-3; ares ISC; MAME BSD-3; GBA_MiSTer GPL-2 text |
| 135 | GameCube | 2M IPL, scrambled: dumped, optional; DSP ROM needed, Dolphin has a free one (terms unchecked) | good: Dolphin and YAGCD notes | RD; homebrew with devkitPro; Dolphin's hardware tests | Dolphin GPL-2+; MAME BSD-3, a skeleton |
| 136 | GP32 | 512K: dumped, needed | good: Samsung data sheet, SDK | NI, ML (gp32); much homebrew | MAME BSD-3, marked not working |
| 137 | Pokémon mini | 4K: dumped, needed; free replacement: PokeMini's FreeBIOS, licence unchecked | good: pokemon-mini.net | NI, ML (pokemini); homebrew | MAME BSD-3; PokeMini GPL-3+; PokemonMini_MiSTer GPL-2 text |
| 138 | Xbox | 512 byte MCPX ROM, 256K BIOS: dumped, needed; free replacement for part: none found | good: xboxdevwiki.net | RD; homebrew with nxdk | xemu GPL-2 as a whole, many files GPL-2+; Cxbx-Reloaded GPL-2+; MAME BSD-3, marked not working |
| 139 | GameKing | 512K: dumped, needed | partial: MAME source, Sitronix data sheet | ML (gameking, gameking3) | MAME GPL-2+; GameKing_MiSTer GPL-2 text, some SPDX headers |
| 140 | Leapster | built-in ROM; MAME loads 2M or more; unverified: the inner parts | poor | NI, ML (leapster) | MAME BSD-3, marked not working |
| 141 | N-Gage | unverified: Symbian 6.1 ROM: dumped by its community, needed | partial: Symbian source once open (EPL, unverified) | NI: Symbian list | EKA2L1 is the known emulator, licence unchecked |
| 142 | iQue Player | unverified: boot ROM and system: dumped; keys belong to each unit | partial: community | not in the lists seen | unverified: ares ISC is said to run it |
| 143 | Zodiac | Palm OS 5.2T: unverified | partial | NI: Palm OS list | none found |
| 144 | Buzztime Home Trivia, Smart Cycle | in each toy: dumped for many | partial: MAME source | ML (buzztime_cart, smartcycle_cart, seven jakks_gamekey lists and more) | MAME BSD-3; many marked not working |
| 145 | InteracTV | unverified: not dumped | poor | unverified: partly in RD | none found |
| 147 | V.Smile | 2M: dumped, optional; Motion's own | partial: MAME source, community | NI, ML (vsmile_cart, vsmilem_cart) | MAME BSD-3, its unSP CPU file GPL-2+ |
| 148 | XaviXPORT | unverified: none in the console | partial: MAME source | MAME machines; lists unchecked | MAME BSD-3 |
| 149 | Juice Box | 8M: dumped, needed | partial: community, Samsung data sheet | ML (juicebox) | MAME BSD-3 |

### Seventh generation (2004 to 2010)

Hardware:

| No. | Name and maker | First release; regions | Processor | Video | Sound | Memory | Media |
|---|---|---|---|---|---|---|---|
| 150 | Nintendo DS (Nintendo); Lite, DSi (Nov 2008) | 21 Nov 2004 [W]; US; Japan Dec 2004 | ARM946E-S, 67 MHz; ARM7TDMI, 33.5 MHz; DSi 134 MHz | two 2D engines, a 3D engine with its own rasteriser rules | 16 channels | 4M, 656K; DSi 16M | cards to 512M, GBA cartridges; DSi: SD, NAND |
| 151 | PlayStation Portable (Sony) | 12 Dec 2004 [W]; Japan; US Mar 2005; Europe Sep 2005 | MIPS R4000 type (Allegrex), 333 MHz, twice; VFPU | GE, 166 MHz | software and Media Engine | 32M, 64M; 4M | UMD 1.8 GB, Memory Stick |
| 153 | Gizmondo (Tiger Telematics) | 19 Mar 2005 [W]; UK | S3C2440 (ARM920T), 400 MHz | Nvidia GoForce 3D 4500 | DAC | 64M, 128M | SD cards, signed |
| 154 | Advanced Pico Beena (Sega Toys); TV Ocha-ken, Carbeena | 2005 [W, M]; Japan | ARM7TDMI type, unverified: 81 MHz | tiles, in Sega's 9H0-0008 chip | in the chip | unknown | book cartridges, SD card |
| 155 | digiBlast (Nikko, Grey Innovation) | Aug or Nov 2005 [S disagree]; Netherlands and Europe | S3C2410 (ARM920T) | in the chip, unverified: 4096 colours | DAC | unknown | cartridges |
| 156 | Game Wave (ZAPiT) | Oct 2005 [W, S]; Canada, US | Mediamatics 8611, a DVD player chip | DVD overlay and bitmap | DVD | 16M, 2M flash | DVD; games in Lua and Z-machine-like files |
| 157 | GP2X (GamePark Holdings); F-200, Wiz (2009), Caanoo (2010) | 10 Nov 2005 [W]; Korea | MP2520F: ARM920T and ARM940T, 200 MHz; Wiz, Caanoo: Pollux ARM926 | in the chip, 320x240 | DAC | 64M; Caanoo 128M | SD cards, Linux |
| 158 | Xbox 360 (Microsoft) | 22 Nov 2005 [W]; US; Europe, Japan Dec 2005 | Xenon, three PowerPC cores, 3.2 GHz, VMX128 | Xenos, 500 MHz, 10M eDRAM | XMA in hardware | 512M | DVD 7 to 8 GB; downloads signed and encrypted |
| 159 | V.Smile Baby (VTech) | 2005 [M] or 2006 [W]; US, Europe | SPG280 series (unSP), 27 MHz | in the chip | in the chip | in the chip | cartridges |
| 160 | V.Flash / V.Smile Pro (VTech) | Sep 2006 [W]; US, Europe 2007 | LSI ZEVIO 1020, ARM926, unverified: 150 MHz | ZEVIO 3D | ZEVIO | unverified: 16M | CD in a caddy |
| 161 | HyperScan (Mattel) | 23 Oct 2006 [W]; US | SPG290 (S+core 7), 108 MHz | SPG290 | in the chip | 16M | CD-ROM; RFID cards |
| 162 | PlayStation 3 (Sony) | 11 Nov 2006 [W]; Japan; US Nov 2006; Europe Mar 2007 | Cell: PPE and 7 SPEs, 3.2 GHz | RSX, 500 MHz | by the SPEs | 256M, 256M | Blu-ray to 50 GB, encrypted; downloads with licences |
| 163 | Wii (Nintendo); Mini | 19 Nov 2006 [W]; US; Japan, Europe Dec 2006 | PowerPC Broadway, 729 MHz; ARM926 Starlet | Hollywood, 243 MHz | as the GameCube | 24M, 64M | 4.7 or 8.5 GB discs, encrypted with a common key; downloads |
| 164 | ClickStart (LeapFrog) | 2007 [S, M]; US | SPG280 series (unSP), 27 MHz | in the chip | in the chip | in the chip | cartridges |
| 165 | Vii, Wireless 60, Zone 60 and similar consoles on Sunplus chips | 2007 [M]; China, US, Europe | SPG200 series, 27 MHz | in the chip | in the chip | in the chip | cartridges, built-in games |
| 168 | Didj (LeapFrog) | 22 Aug 2008 [S]; US | LF1000 / Pollux ARM926, 393 MHz | in the chip, simple 3D | DAC | unverified: 32M | cartridges, Linux |
| 169 | Dingoo A320, GCW Zero (2013) and other open handhelds for emulators | 2009 [W]; China, US | Ingenic JZ4732, JZ4770 (MIPS) | in the chip | DAC | 32M; 512M | flash, SD |
| 170 | Zeebo (TecToy, Qualcomm) | 25 May 2009 [S]; Brazil; Mexico Nov 2009 | MSM7201A type: ARM11, 528 MHz, ARM9, DSP | Adreno 130 | QDSP5 | unverified: 160M | downloads only to flash; service closed |
| 171 | Pandora (OpenPandora) | 21 May 2010 [W]; UK, Germany | OMAP3530, Cortex-A8, 600 MHz | PowerVR SGX530 | codec | 256M, 512M | SD, Linux |
| 172 | Leapster Explorer (LeapFrog); LeapPad tablets (2011 on), Leapster GS | Jun or Jul 2010 [S]; US | LF1000, LF2000 (ARM926), 393 MHz up | in the chip | DAC | unverified: 64M | cartridges, downloads, Linux |
| 173 | MobiGo, MobiGo 2 (VTech); V.Reader, Storio, InnoTab (2011), InnoTV | Jun 2010 [S]; US, Europe | GeneralPlus unSP 2.0 type; tablets: ARM926, 240 MHz | in the chip | in the chip | unknown | cartridges, downloads |
| 174 | OnLive (OnLive) | Nov or Dec 2010 [W disagrees with itself]; US | a video decoder | streamed | streamed | unknown | unverified: none: the service closed in 2015 |

Firmware, documents, software and open source:

| No. | Name | Firmware | Documents | Software to test with | Open source, with its licence |
|---|---|---|---|---|---|
| 150 | Nintendo DS | two BIOSes, 4K and 16K, and 256K firmware: dumped; free replacement: the DraStic BIOS in melonDS, BSD-2 | good: GBATEK | NI; ML (nds); homebrew by libnds; rockwrestler tests (no licence file found) | melonDS GPL-3; DeSmuME GPL-2+; dust GPL-3; MAME BSD-3, marked not working |
| 151 | PlayStation Portable | firmware in flash; PPSSPP replaces it with high-level code; unverified: boot ROM's dump | good for its system calls, partial for the Media Engine | NI, RD; homebrew; pspautotests (licence file is a placeholder) | PPSSPP GPL-2+ |
| 153 | Gizmondo | Windows CE in flash: only a 2K loader in MAME | poor for the GoForce | unverified: 8 to 14 games | MAME BSD-3, marked not working |
| 154 | Advanced Pico Beena | none for the Beena in MAME; others built in | partial: MAME source | NI, ML (sega_beena_cart, tvochken, carbeena_cart) | MAME BSD-3 |
| 155 | digiBlast | none loaded in MAME | partial: Samsung data sheet, MAME source | ML (digiblast_cart) | MAME BSD-3 |
| 156 | Game Wave | unverified: not dumped | poor: one study of a disc (multimedia.cx) | unverified: 13 titles | none found |
| 157 | GP2X | boot loader and kernel, 0.4M and 0.6M: dumped | good: data sheet, open system | free homebrew archives | MAME BSD-3, marked not working |
| 158 | Xbox 360 | boot chain and system in flash; high-level code stands in for it; keys for each console | partial: free60 and Xenia documents | NI, RD | Xenia BSD-3 |
| 159 | V.Smile Baby | 8M: dumped, needed | partial: MAME source | ML (vsmileb_cart) | MAME BSD-3, marked not working |
| 160 | V.Flash / V.Smile Pro | 2M: dumped, needed | poor to partial: the ZEVIO is also in the TI-Nspire | ML (vsmile_cd) | MAME BSD-3, marked not working |
| 161 | HyperScan | 1M and 32K: dumped, needed | partial: Sunplus's documents, MAME source | ML (hyperscan, hyperscan_card); 5 games | MAME BSD-3, marked not working |
| 162 | PlayStation 3 | system software: Sony offers the update file for download; keys needed | partial: Sony's Cell books, community wiki (refuses scripts) | NI (PSN), RD | RPCS3 GPL-2.0-only by its README: not usable |
| 163 | Wii | system in 512M flash; high-level code stands in for it; keys needed | good: wiibrew.org | NI (digital), RD; homebrew | Dolphin GPL-2+ |
| 164 | ClickStart | 8M: dumped, needed | partial: MAME source | ML (clickstart_cart) | MAME BSD-3, marked not working |
| 165 | Vii, Wireless 60, Zone 60 and similar consoles on Sunplus chips | built in: dumped, needed | partial | ML (vii) | MAME BSD-3 |
| 168 | Didj | unverified: Linux in flash | partial: Linux sources published | ML (leapfrog_didj_cart) | none found beyond MAME's Explorer |
| 169 | Dingoo A320, GCW Zero | Linux or uC/OS | partial | homebrew archives | none checked |
| 170 | Zeebo | 132M flash dump in MAME | poor | NI (Mobile - Zeebo); 56 games [S] | MAME BSD-3, a skeleton; Infuse: unfinished, licence unchecked |
| 171 | Pandora | Linux, free | good | free software | QEMU has parts of the OMAP3, GPL-2 as a whole |
| 172 | Leapster Explorer | inner ROM not dumped | partial | ML (leapster_explorer_cart) | MAME BSD-3, marked not working |
| 173 | MobiGo, MobiGo 2 | dumped for several models | poor | ML (mobigo_cart, vtech_storio_cart, vtech_innotab_cart, vtech_innotv_cart) | MAME BSD-3, all marked not working |
| 174 | OnLive | none useful | nothing to run | none | none |

### Eighth and ninth generations (2011 to 2026)

Apart from the Evercade and the boxes that run emulators, most of these either are still sold, or were until recently, or rely on encrypted media and shops that close. Section 5 says what that means.

Hardware:

| No. | Name and maker | First release; regions | Processor | Video | Sound | Memory | Media |
|---|---|---|---|---|---|---|---|
| 175 | Nintendo 3DS (Nintendo); 2DS, New 3DS (Oct 2014) | 26 Feb 2011 [W]; Japan; Europe, US Mar 2011 | two ARM11 MPCore, 268 MHz (New: four, 804); ARM946; ARM7 | PICA200, stereo | Teak DSP | 128M, 6M; New 256M | cards to 4 GB, encrypted; SD downloads |
| 176 | Xperia Play (Sony Ericsson) | Mar 2011 [W]; worldwide | Snapdragon, 1 GHz | Adreno 205 | codec | unverified: 512M | microSD, downloads |
| 177 | PlayStation Vita (Sony); PlayStation TV (Nov 2013) | 17 Dec 2011 [W]; Japan; elsewhere Feb 2012 | 4 Cortex-A9; MIPS and other helpers | PowerVR SGX543MP4+ | codecs | 512M, 128M | cards to 4 GB, own memory cards, encrypted |
| 178 | Neo Geo X (Tommo), Game Gadget (Blaze) and other handhelds sold with an emulator | 2012 [W] | Ingenic MIPS | in the chip | DAC | unverified | SD cards |
| 179 | CT510 / iSec (eedoo, Lenovo) | 29 Apr 2012 [S]; China | unknown | unknown, camera control | unknown | unknown | hard disk, downloads |
| 180 | Wii U (Nintendo) | 18 Nov 2012 [W]; US; Europe Nov, Japan Dec 2012 | Espresso, three PowerPC cores, 1.24 GHz; ARM926 | Latte (R700 type), 550 MHz | DSP | 2G | 25 GB discs, encrypted; downloads |
| 181 | Ouya; GameStick (Nov 2013), MOJO (Dec 2013), Nvidia Shield (2013 on), Fire TV, Nexus Player, Forge TV (2015) | 25 Jun 2013 [W]; US | Tegra 3 and other ARM chips | GeForce ULP and others | codec | 1G up | downloads; shops closed for several |
| 182 | PlayStation 4 (Sony); Slim, Pro (2016) | 15 Nov 2013 [W]; US; Japan Feb 2014 | 8 AMD Jaguar cores, 1.6 GHz; Pro 2.13 | AMD Liverpool, 800 MHz | by software | 8G | Blu-ray to 50 GB, encrypted; downloads |
| 183 | Xbox One (Microsoft); S (2016), X (2017) | 22 Nov 2013 [W]; US, Europe | 8 AMD Jaguar cores, 1.75 GHz | AMD Durango, 853 MHz | SHAPE | 8G | Blu-ray, encrypted; downloads |
| 185 | LeapTV (LeapFrog) | 20 Oct 2014 [S]; US | unknown ARM | unknown | unknown | unknown | cartridges, downloads |
| 187 | Steam Machine (Valve and partners) | unverified: 10 Nov 2015; US, Europe; Valve's own in 2026: mid-year by one source [S], not confirmed | PC | PC | PC | PC | downloads |
| 189 | Nintendo Switch (Nintendo); Lite, OLED | 3 Mar 2017 [W]; worldwide | Tegra X1: 4 Cortex-A57, 1.02 GHz | Maxwell, to 768 MHz | DSP | 4G | cards to 32 GB, encrypted; downloads |
| 191 | Evercade (Blaze); VS (2021), EXP, Super Pocket, Nexus (30 Oct 2026) | May 2020 [W]; UK, worldwide | ARM Cortex-A7, unverified: 1.2 GHz | in the chip | codec | unverified: 256M | cartridges holding emulator files, unverified: signed or encrypted |
| 192 | PlayStation 5 (Sony); Pro (Nov 2024) | 12 Nov 2020 [W]; Japan, US; elsewhere 19 Nov | 8 AMD Zen 2 cores, 3.5 GHz | RDNA 2, 2.23 GHz | Tempest | 16G | UHD Blu-ray to 100 GB, encrypted; downloads |
| 193 | Xbox Series X and S (Microsoft) | 10 Nov 2020 [W]; worldwide | 8 AMD Zen 2 cores, to 3.8 GHz | RDNA 2, 12 or 4 TFLOPS | hardware | 16G or 10G | UHD Blu-ray, downloads, encrypted |
| 194 | Atari VCS (Atari), Polymega (Playmaji), Atari 2600+ and 7800+, Analogue Pocket and other modern players of old cartridges | 2021 on [W] | PC or ARM with emulators; Analogue: FPGA | as emulated | as emulated | as emulated | old cartridges and discs |
| 195 | Steam Deck (Valve), ROG Ally, Ayaneo, GPD, Legion Go and other handheld PCs | 25 Feb 2022 [W] for the Steam Deck; GPD Win 2016 | AMD Zen 2 or later | RDNA 2 or later | PC | 16G | downloads |
| 198 | Nex Playground (Nex) | 2023 [W]; US | Amlogic A311D2 | Mali | codec | unverified | downloads, subscription |
| 199 | epico (Sega Toys) | 10 Oct 2024 [W]; Japan | unknown | unverified: HDMI output | unknown | unknown | book cartridges, pen |
| 200 | Nintendo Switch 2 (Nintendo) | 5 Jun 2025 [W]; worldwide | 8 Cortex-A78C | Nvidia T239, Ampere type | unverified: DSP | 12G | cards and key cards, encrypted; downloads |

Firmware, documents, software and open source:

| No. | Name | Firmware | Documents | Software to test with | Open source, with its licence |
|---|---|---|---|---|---|
| 175 | Nintendo 3DS | boot ROMs and system in flash: dumped; high-level code stands in for it; keys needed | good: 3dbrew.org | NI; homebrew by libctru | Azahar GPL-2+ headers; Panda3DS GPL-3 |
| 176 | Xperia Play | Android 2.3 | poor for the GPU | Android packages | none checked |
| 177 | PlayStation Vita | system software, keys and per-game licences needed | partial | NI | Vita3K GPL-2+ |
| 178 | Neo Geo X | a Linux system with an emulator | partial | the emulated games | none needed: run the games on their own console |
| 179 | CT510 / iSec | not dumped, by the sources found | poor | nothing found archived | none found |
| 180 | Wii U | system in flash; high-level code stands in for it; keys needed | good: wiiubrew.org | NI (digital) | Cemu MPL-2.0 |
| 181 | Ouya | Android, by device | poor for the GPUs | unverified: Ouya games archived by its community | none checked |
| 182 | PlayStation 4 | system software; high-level code stands in for part; keys needed | partial | not in the lists seen | shadPS4 GPL-2+; GPCS4 GPL-3; fpPS4 LGPL-2.1 |
| 183 | Xbox One | system not opened to the same degree; no hardware emulator found [S] | poor | not in the lists seen | no emulator of the hardware found; compatibility layers only [S] |
| 185 | LeapTV | unverified: not dumped | poor | none seen | none found |
| 187 | Steam Machine | a PC with Linux | good | a PC library, tied to accounts | not an emulation target: a PC |
| 189 | Nintendo Switch | system software and console keys needed | good: switchbrew.org | not in the lists seen; homebrew by libnx | Ryujinx MIT and yuzu GPL-3 (both unchecked; both projects ended in 2024) |
| 191 | Evercade | Linux in flash | poor; closed | many modern games for old consoles | none checked |
| 192 | PlayStation 5 | system software and keys needed | poor | not in the lists seen | KytyPS5, SharpEmu: early, some games start [S]; licences unchecked |
| 193 | Xbox Series X and S | as the Xbox One | poor | not in the lists seen | none found |
| 194 | Atari VCS | own systems | partial | the old consoles' games | none needed: run the games on their own console |
| 195 | Steam Deck | PC firmware | good | a PC library | not an emulation target: a PC |
| 198 | Nex Playground | Android | poor | online only | none found |
| 199 | epico | unverified: not dumped | poor | on sale | none found |
| 200 | Nintendo Switch 2 | system software and keys needed | poor | on sale | early experiments only [S]; licences unchecked |

### Built-in LCD, LED and learning handhelds (one group, 1976 on)

The task for these is the display and the 4-bit processor. They are one group by agreement, not one list.

Hardware:

| No. | Name and maker | First release; regions | Processor | Video | Sound | Memory | Media |
|---|---|---|---|---|---|---|---|
| 8 | Mattel, Coleco, Entex, Bandai, Tomy LED and fluorescent handhelds, Simon, Merlin (**done**) | 1976 on [W]; worldwide | TMS1000, HMCS40, uCOM-4, COP400, PIC, MN1400 | LEDs, fluorescent displays | piezo | in the CPU | built in |
| 25 | LK-3000, Quiz Wiz, K28 and other learning handhelds with cartridges (K28, Quiz Wiz and LK-3000 **done**) | 1979 [M]; Quiz Wiz 1980 [S]; US | COP400, TMS1000 kin and others | LED or LCD | speech on some (TMS5100 kin) | in the CPU | cartridges |
| 28 | OMNI Entertainment System (Milton Bradley) | 1980 [S]; US | unknown | number displays | 8-track tape sound | unknown | 8-track cartridges with data |
| 30 | Game & Watch (Nintendo) (**done**); Mini Classics | 1980 [W]; unverified: 28 Apr; Japan | Sharp SM5A, SM510, SM511 | segment LCD over a printed picture | piezo | in the CPU, 64 to 128 bytes | built in |
| 33 | Tiger, VTech, Konami, Casio, Elektronika IM and other LCD games; Tamagotchi and kin (1996) (104 LCD games **done**) | 1981 on; worldwide | SM510 kin, KS56, E0C6200, COB chips | segment LCD | piezo | in the CPU | built in |
| 67 | Etch A Sketch Animator 2000 (Ohio Art) | 1988 [S]; US | unknown | LCD | piezo | 196K [S] | 4 cartridges [S] |
| 84 | Barcode Battler (Epoch); II (1992) | 1991 [W]; Japan, Europe | unverified: NEC uPD75316 | LCD | piezo | in the CPU | barcode cards |
| 152 | Monon Color (M&D, China), C2 Color and other Chinese learning handhelds | unverified: 2005 to 2014; China | unverified: Mythroad and AX208 types; 8051 kin | small colour LCD | in the chip | in the chip | cartridges |

Firmware, documents, software and open source:

| No. | Name | Firmware | Documents | Software to test with | Open source, with its licence |
|---|---|---|---|---|---|
| 8 | Mattel, Coleco, Entex, Bandai, Tomy LED and fluorescent handhelds, Simon, Merlin | each chip's ROM: several hundred dumped | good: MAME source, Sean Riddle | MAME machines, not lists | MAME hh_tms1k, hh_hmcs40 and kin: BSD-3 |
| 25 | LK-3000, Quiz Wiz, K28 and other learning handhelds with cartridges | dumped for several | partial: MAME source | ML (lk3000, quizwiz, k28) | MAME BSD-3 (lk3000, k28 read) |
| 28 | OMNI Entertainment System | unverified: not dumped | poor | tapes | none found |
| 30 | Game & Watch | unverified: each chip's ROM: dumped for nearly all | good: MAME source; Sharp data sheets | MAME machines (176 in hh_sm510); pictures (SVG) are drawn by hand, their terms unverified | MAME hh_sm510 BSD-3; GnW_MiSTer mixed headers |
| 33 | Tiger, VTech, Konami, Casio, Elektronika IM and other LCD games | many dumped, many not | partial | MAME machines | MAME BSD-3 in the files read |
| 67 | Etch A Sketch Animator 2000 | unverified: not dumped | poor | 4 cartridges | none found |
| 84 | Barcode Battler | unverified: MAME status | partial | cards | unchecked |
| 152 | Monon Color | C2: loader not dumped; Monon: dumped | poor | ML (monon_color, c2color_cart) | MAME BSD-3 (c2color read, a skeleton) |

### Homebrew and maker consoles (2004 to 2026)

Most are open designs with free software, which suits testing. Some are still sold by their makers, who publish the documents.

Hardware:

| No. | Name and maker | First release; regions | Processor | Video | Sound | Memory | Media |
|---|---|---|---|---|---|---|---|
| 146 | XGameStation Micro, Pico; HYDRA (Nurve, Parallax) | 2004 [S]; HYDRA about 2007 [S]; US | Ubicom SX52, 80 MHz; HYDRA: Propeller, 8 cores, 80 MHz | made by the program | AY type or by the program | 128K; 32K | program memory, HYDRA cartridges |
| 166 | Meggy Jr RGB, Hackvision, TVGO and other small AVR kits | unverified: 2008 to 2010; US | ATmega168, 328 | 8x8 LEDs or TV by the program | by the program | 1K or 2K | program memory |
| 167 | Uzebox (**done**) | 2008; Canada | ATmega644 | by the program | PWM | 4K | flash, SD |
| 184 | Gamebuino; META (2018) | 2014 [S]; France | ATmega328P, 16 MHz; META SAMD21 | 84x48 LCD; META 160x128 | PWM; DAC | 2K; 32K | SD card |
| 186 | Arduboy (Arduboy Inc.); FX | 2015 [M], 2016 [W]; US | ATmega32U4, 16 MHz | 128x64 OLED, SSD1306 | 2 pins, PWM | 2.5K | program memory; FX 16M flash |
| 188 | Pokitto | unverified: 2017; Finland | LPC11U68 Cortex-M0+, 48 MHz | 220x176 LCD, ST7775 | DAC, PWM | 36K | program memory, SD card |
| 190 | PyBadge, PyGamer, Meowbit, PicoSystem, 32blit, Thumby (2022), ESP32 handhelds and other maker consoles | 2019 to 2022 [S, W] | SAMD51, STM32, RP2040, ESP32 | small colour or mono LCDs | PWM, DAC | 192K to 520K and more | flash, SD card |
| 196 | Playdate (Panic) | 18 or 19 Apr 2022 [S]; US | STM32F746, Cortex-M7, unverified: 168 MHz | 400x240, 1 bit | codec, synthesiser in firmware | unverified: 16M | downloads to 4 GB flash; unverified: own shop's games encrypted |
| 197 | Agon Console8 (Heber) (**done**) | 2023; UK | eZ80F92, 18.432 MHz | VDP on an ESP32 | the VDP's | 512K | SD card |
| 201 | GameTank (Clydeware) | funded 2025 to 2026 [S]; shipping not confirmed; US | W65C02S, unverified: 3.58 MHz; a second for sound | 128x128 frame buffer and blitter | second 65C02 and DAC | 32K, unverified: 512K sprites | flash cartridges, 2M |

Firmware, documents, software and open source:

| No. | Name | Firmware | Documents | Software to test with | Open source, with its licence |
|---|---|---|---|---|---|
| 146 | XGameStation Micro, Pico | none; HYDRA: 32K ROM in the Propeller, unverified: published by its maker | good: books and data sheets | small free library | MAME's Propeller: none seen; licences unchecked |
| 166 | Meggy Jr RGB, Hackvision, TVGO and other small AVR kits | none | good: open hardware | small free library, scattered | none found |
| 167 | Uzebox | none | in Vitrine | ML | in Vitrine |
| 184 | Gamebuino | loader, free (terms unchecked) | good: open hardware | free games, licences by game | Gamebuino library LGPL-3+; simulators unchecked |
| 186 | Arduboy | Arduino loader, free | good: open hardware | NI, many free games | MAME BSD-3, marked not working; Arduboy_MiSTer GPL-2 text; Arduboy2 library BSD-3 |
| 188 | Pokitto | unverified: loader in NXP's ROM | good: open hardware | free games | library's licence unchecked |
| 190 | PyBadge, PyGamer, Meowbit, PicoSystem, 32blit, Thumby | unverified: RP2040 boot ROM: BSD-3; ESP32 ROM: closed | good | free games | Thumby library CC BY-SA 3.0; emulators unchecked |
| 196 | Playdate | firmware closed, not free | good for its API (sdk.play.date), poor for its firmware | many free games; still sold | Cranked, incomplete; described as MIT, one file read says GPL-2: unchecked |
| 197 | Agon Console8 | in Vitrine | in Vitrine | free software | in Vitrine |
| 201 | GameTank | none | good: wiki.gametank.zone, open design | free games and SDK | GameTankEmulator MIT |

## 3. Licences

### Emulators that can be a base for ported code

Read from the project's own licence file, with a sample of source headers. Every file ported still needs its own header read.

| Project | Licence | Systems |
|---|---|---|
| ares | ISC | 2600, 5200, ColecoVision, NES, Master System, Mega Drive with CD, 32X and LaserActive, PC Engine, SNES, Neo Geo, Game Boy, GBA, Neo Geo Pocket, WonderSwan, N64, PlayStation, Saturn, SG-1000, My Vision |
| BizHawk's own C# cores | MIT | 2600, 7800, ColecoVision, Channel F, Vectrex, Intellivision, Odyssey², PC Engine, Game Boy, NES with disk system, Master System; CP1610, F8, HuC6280, SM83 processors |
| MAME | BSD-3-Clause by default; some files GPL-2.0-or-later or LGPL-2.1-or-later | nearly all. The GPL-2+ drivers seen: Arcadia, Channel F, VC 4000, Lynx, Gamate, GameKing, Game Master, Supervision, PlayStation. GPL-2+ devices: Super FX, SNES PPU, NES APU, TIA sound, unSP. LGPL-2.1+: Saturn, Dreamcast, Virtual Boy, S-DSP |
| Mesen2 | GPL-3.0 | NES, SNES, Game Boy, GBA, PC Engine, Master System, WonderSwan |
| SameBoy | MIT, but for its iOS and HexFiend folders | Game Boy, Color, Super Game Boy, with free boot ROMs |
| mGBA; Cemu | MPL-2.0 | GBA; Wii U |
| NanoBoyAdvance; melonDS; dust | GPL-3.0 | GBA; DS; DS |
| Gearsystem, Gearboy, Gearcoleco, Gearlynx, Geargrafx | GPL-3.0 | Sega 8-bit, Game Boy, ColecoVision, Lynx, PC Engine |
| Stella; ProSystem and A7800; Altirra | GPL-2.0-or-later | 2600; 7800; Atari 8-bit and 5200 |
| Mednafen and its Beetle versions | GPL-2.0-or-later where a header exists; some files have none | Lynx, WonderSwan, Virtual Boy, Neo Geo Pocket, PC-FX, PC Engine, Saturn, PlayStation |
| Nuked-MD; Nuked-OPN2 | GPL-2.0-or-later; LGPL-2.1 | Mega Drive chips at gate level |
| Ymir; Yabause | GPL-3.0; GPL-2.0-or-later | Saturn |
| PCSX-Redux; SwanStation | GPL-2.0-or-later; GPL-3.0 | PlayStation |
| gopher64; mupen64plus; cen64; parallel-rdp | GPL-3.0; GPL-2.0-or-later; BSD-3-Clause; MIT | Nintendo 64 |
| Flycast; reicast | GPL-2.0-or-later (one file sampled says GPL-2 only); BSD-3-Clause | Dreamcast |
| PCSX2; Play!; DobieStation | GPL-3.0-or-later; BSD; GPL-3.0 | PS2 |
| Dolphin | GPL-2.0-or-later | GameCube, Wii |
| xemu; Cxbx-Reloaded | GPL-2.0 as a whole, through QEMU; GPL-2.0-or-later | Xbox |
| PPSSPP; DeSmuME | GPL-2.0-or-later | PSP; DS |
| Azahar; Panda3DS | GPL-2.0-or-later headers; GPL-3.0 | 3DS |
| Vita3K; shadPS4 | GPL-2.0-or-later | Vita; PS4 |
| Xenia | BSD-3-Clause | Xbox 360 |
| PokeMini; Potator; LoopyMSE; PD777; Geolith; GameTankEmulator | GPL-3.0-or-later; public domain; GPL-3.0; MIT; BSD-3-Clause; MIT | Pokémon mini; Supervision; Loopy; Cassette Vision; Neo Geo; GameTank |
| MiSTer cores | GPL-3.0, GPL-2.0 text, or no licence file, by core; many files have no header | useful to read; check each file before porting |

### Not usable as a source of code

| Project | Why |
|---|---|
| Genesis Plus GX, PicoDrive, Snes9x, FBNeo | non-commercial terms |
| Opera and other FreeDO descendants (3DO) | changed LGPL that forbids commercial use |
| DuckStation | CC BY-NC-ND 4.0 |
| RPCS3, Gambatte, GBE+ | GPL-2.0 only |
| Nuance (Nuon) | the first author's code has non-profit terms |
| CeDImu, siena, trapexit's portfolio_os | no licence file found |

### Free test programs and firmware

| Item | Licence |
|---|---|
| Game Boy: mooneye, SameSuite, dmg-acid2, cgb-acid2 | MIT |
| GBA: jsmolka's gba-tests, the mGBA suite | MIT |
| SNES: gilyon's snes-tests | MIT |
| N64: n64-systemtest; PeterLemon's N64 tests; libdragon | MIT; Unlicense; Unlicense |
| PlayStation: ps1-tests | MIT |
| WonderSwan: ws-test-suite | MIT |
| PS2: ps2autotests | ISC |
| 240p test suite, many consoles | GPL-2.0 text; "or later" unchecked |
| NES: the nes-test-roms collection | no licence file; for local runs only |
| Boot ROMs: SameBoy (Game Boy), Cult of GBA (GBA), OpenBIOS (PlayStation) | MIT |
| DraStic BIOS in melonDS (DS) | BSD-2-Clause type |
| nullbios in ngdevkit (Neo Geo) | LGPL-3.0-or-later |
| AltirraOS for the 5200 | GNU all-permissive; already in `firmware/atari800/` |

**AccuracyCoin**, the NES accuracy test, has a licence of its own, "MIT + NO CLAUDE". It gives no permission to Anthropic or
Claude, and isn't compatible with the GPL. Work done with Claude shouldn't use, run or copy it.

The boot code of the 32X and the N64 can be passed over with a few lines of set-up, as other emulators do. For ColecoVision,
Intellivision, Odyssey², Channel F, Mega-CD, PC Engine CD, 3DO, and Disk System no free firmware was found; the tests for these
need ROMs of our own that stand in for it.

## 4. Groups by implementation

"No." lists the consoles by their numbers in section 6. Bold numbers are done. Sizes: small is a new model or a thin core on existing chips; medium has one or two new chips; large has several, or one with exacting timing; very large is several times a large one.

### 1. Ball games and other hard-wired consoles

- No.: 1 Magnavox Odyssey; 2 Odyssey copies; 3 Ping-O-Tronic; 4 Odyssey 100 to 500; 5 TV Tennis Electrotennis; 6 Home Pong, Super Pong and later; 7 AY-3-8500 family consoles; 9 Other one-chip families; 11 PC-50x family; 12 Telstar Arcade; 13 Video Mate TV Jack 1000 to 5000; 16 Color TV-Game 6, 15, Racing 112, Block Kuzushi, Computer TV Game.
- In Vitrine now: The monitor and beeper models.
- New: Either a small netlist simulator fed with traced chips, or each game written as a behaviour model.
- Size: medium for the AY-3-8500 and its relatives, small for each further chip. Large for a general discrete-logic simulator, because the 1972 to 1975 machines have no chip to model.
- What follows from it: Several hundred Pong consoles differ only in case, controls and chip, so one chip model with a list of cases covers most.

### 2. Built-in LCD, LED and fluorescent handhelds

- No.: 8 Mattel, Coleco, Entex, Bandai, Tomy LED and fluorescent handhelds, Simon, Merlin; 25 LK-3000, Quiz Wiz, K28 and other learning handhelds with cartridges; 30 Game & Watch; 33 Tiger, VTech, Konami, Casio, Elektronika IM and other LCD games; 49 Digi Casse; 84 Barcode Battler; 107 R-Zone.
- In Vitrine now: COP400 (COP420, COP421), MCS-48.
- New: SM5A, SM510, SM511, TMS1000, HMCS40, uCOM-4; a segment display drawn from pictures.
- Size: large: the 4-bit processors are small, but there are several hundred games, each with its own display picture.
- What follows from it: R-Zone, Microvision, Select-A-Game and LK-3000 share the processors.

### 3. Fairchild F8

- No.: 10 Channel F; **14** VideoBrain; 19 Game Machine.
- In Vitrine now: F8 (3850), 3853 I/O; the VideoBrain is done.
- New: Channel F video, 3 tones; the 38T56 single-chip version.
- Size: small: one frame buffer and one processor that exists.
- Reference: BizHawk's C# Channel F core (`src/BizHawk.Emulation.Cores/Consoles/Fairchild/ChannelF`), which Vitrine's user wrote. Its accuracy
  is unproven, so check it against the hardware documents and test programs before following it.
- What follows from it: Channel F first, then the VTech Game Machine.

### 4. RCA CDP1802

- No.: 15 Studio II; 22 Visicom COM-100.
- In Vitrine now: CDP1802, CDP1861, CDP1862 and CDP1864 types, beeper.
- New: Memory maps, keypads, the clones' colour.
- Size: small: everything but the board exists.
- What follows from it: Studio II, MPT-02 and its clones, Visicom.

### 5. Atari TIA and MARIA

- No.: 17 Atari 2600; 61 Atari 7800 ProSystem.
- In Vitrine now: 6502 (cycle-stepped), 6532, POKEY, YM2151.
- New: TIA picture and sound to the colour clock; MARIA; cartridge bank schemes, among them ones with an ARM.
- Size: medium: the TIA is timing work, the bank schemes are many. MARIA adds a second medium piece.
- What follows from it: The 7800 contains a whole 2600.

### 6. Signetics 2650 with 2636 or 2637

- No.: 21 VC 4000 family; 36 Arcadia 2001 family.
- In Vitrine now: 2650 (the Instructor 50 is done).
- New: 2636 PVI, 2637 UVI.
- Size: medium: two video chips, each with collision and sound; about 60 machine names.
- What follows from it: VC 4000 family, then the Arcadia family.

### 7. MCS-48 consoles

- No.: 24 Odyssey²; 35 Adventure Vision; 43 Videopac+ G7400.
- In Vitrine now: 8048 and relatives, COP421, SP0256.
- New: 8244 and 8245, EF9340 and EF9341, COP411, the spinning mirror's picture.
- Size: medium for the Odyssey² (8244 timing), small for the other two.
- What follows from it: Odyssey², then G7400, then Adventure Vision.

### 8. General Instrument CP1610

- No.: 18 Champion 2711; 29 Intellivision.
- In Vitrine now: AY-3-8910 type sound, SP0256.
- New: CP1610, STIC, AY-3-8800 GIC, AY-3-8914 register order.
- Size: medium: a new processor, and the STIC steals its bus.
- What follows from it: Champion 2711 is the smaller machine and shares the processor.

### 9. Z80 or 6502 with a TMS9918

- No.: **31** CreatiVision and clones; 37 ColecoVision; 40 My Vision KH-1000; **41** Pyuuta Jr.; 45 Othello Multivision FG-1000, FG-2000; **46** SG-1000, SG-1000 II; 53 Bridge Companion; 56 Zemmix CPC-50 to CPG-120; 57 Dina.
- In Vitrine now: Z80, 6502, TMS9918, V9938, SN76489, AY-3-8910; the SG-1000, Pyuuta Jr. and CreatiVision are done, and the Adam runs ColecoVision cartridges.
- New: Memory maps, controllers, the Super Game Module, Korean MSX set-ups.
- Size: small each: new models or thin new cores.
- What follows from it: ColecoVision also covers Dina and Splice Vision; Zemmix is an MSX model; Othello Multivision is an SG-1000 model.

### 10. Consoles made from home computers

- No.: 38 Atari 5200 SuperSystem; **63** Atari XEGS; **77** C64GS; **80** GX4000; **85** CDTV; **95** Amiga CD32.
- In Vitrine now: Atari 800, C64, CPC and Amiga cores; XEGS, C64GS, GX4000, CDTV and CD32 are done.
- New: The 5200's memory map, analogue sticks and four ports.
- Size: small: a model of the Atari core. A free BIOS for it already ships in `firmware/atari800/`.
- What follows from it: 5200.

### 11. 6847-type video

- No.: **20** M-1000; 27 Super Vision 8000; 47 Compact Vision TV Boy.
- In Vitrine now: Z80, 6800 family, 6847, AY-3-8910; the APF is done.
- New: S68047 differences, the TV Boy's processor in the cartridge.
- Size: small.
- What follows from it: Super Vision 8000, TV Boy.

### 12. NEC single-chip machines

- No.: 34 Cassette Vision and Jr.; 51 Super Cassette Vision; 52 Game Pocket Computer; 79 Game Master.
- In Vitrine now: uPD7801 (the Casio FP-1100's), HD44102.
- New: uPD777 and 778, uPD78C06, uPD78C11, EPOCH TV-1, uPD1771C.
- Size: medium: the uPD777 is a console in one chip, and the TV-1 and 1771 are known only through MAME.
- What follows from it: Cassette Vision, then Super Cassette Vision, Game Pocket, Game Master.

### 13. Vectrex

- No.: 39 Vectrex.
- In Vitrine now: 6809, 6522, AY-3-8910, the monitor model.
- New: A vector screen: beam movement, drift, brightness, glow.
- Size: medium: the chips exist and the picture is the work.
- What follows from it: Later vector machines.

### 14. One-offs of the early 1980s

- No.: **23** Bally Professional Arcade; **42** RX-78 Gundam; 48 PV-1000; 64 Video Art; 70 Socrates.
- In Vitrine now: Z80, EF9367, 6805 relatives (68HC05); the Astrocade and RX-78 are done.
- New: PV-1000's D65010G031, 6805R2, Socrates video and sound.
- Size: small each, medium for Socrates (undumped keyboard controller).
- What follows from it: None shared.

### 15. Famicom and NES

- No.: 44 Famicom; 58 Famiclones; 60 Family Computer Disk System.
- In Vitrine now: 6502, YM2413 (VRC7's relative), quick disk, tape.
- New: 2A03 and 2A07, 2C02 and RGB and PAL kinds, several hundred cartridge boards, expansion sound, disk system; later VT02 to VT32.
- Size: large: the machine is medium, but the boards are the coverage.
- What follows from it: Disk System, Titler and Twin Famicom, famiclones, the VT toy consoles.

### 16. Sega 8-bit

- No.: 55 Sega Mark III; 82 Game Gear.
- In Vitrine now: Z80, TMS9918, SN76489, YM2413.
- New: Mode 4 of the 315-5124 and 5246, Game Gear palette, mappers, 3D glasses.
- Size: medium for the Master System, small for the Game Gear after it.
- What follows from it: Game Gear; the Mega Drive's Master System mode; later Dina kinds.

### 17. Mega Drive family

- No.: 72 Mega Drive; 87 Mega-CD; 93 Pico; 98 Copera, Mixt Book Player; 102 32X.
- In Vitrine now: 68000, Z80, YM2612, SN76489, uPD7759, RF5C164 type, optical discs.
- New: 315-5313 VDP, SSP1601, Mega-CD ASIC, SH-2, 32X VDP.
- Size: large: the VDP's timing; Mega-CD and 32X are each a machine as large again. Pico small, Copera small once its chips are identified.
- What follows from it: Mega Drive before all; 32X also gives the SH-2 for the Saturn; LaserActive needs Mega-CD.

### 18. PC Engine family, and the V810 machines

- No.: 66 PC Engine; 73 CD-ROM²; 76 SuperGrafx; 105 PC-FX; 110 Virtual Boy.
- In Vitrine now: MSM5205, optical discs, SCSI.
- New: HuC6280, 6260, 6270, 6202; V810; HuC6261, 6271, 6272, 6230; the Virtual Boy's VIP and VSU.
- Size: medium for the PC Engine, medium for CD, small for the SuperGrafx, medium for the Virtual Boy, large for the PC-FX.
- What follows from it: The HuC6270 returns in the PC-FX; the V810 in both PC-FX and Virtual Boy.

### 19. Super Famicom family

- No.: 83 Super Famicom; 99 Super Game Boy; 109 Satellaview; 117 Sufami Turbo.
- In Vitrine now: 65C816 (cycle-accurate).
- New: S-PPU, SPC700, S-DSP, DMA; Super FX, SA-1, uPD7725 and 96050, CX4, S-DD1, SPC7110, an ARM6.
- Size: very large: a dot-accurate PPU, sound on its own clock, and more than ten cartridge processors.
- What follows from it: Satellaview and Sufami Turbo are cartridges; Super Game Boy needs the Game Boy too.

### 20. Neo Geo and CPS

- No.: 81 Neo Geo AES; 100 Neo Geo CD, CDZ; 103 CPS Changer.
- In Vitrine now: 68000, Z80, YM2610 (in ymfm), YM2151, optical discs.
- New: LSPC, cartridge protection; CPS-A and CPS-B, MSM6295, QSound.
- Size: large for the Neo Geo, medium for its CD and for the CPS Changer.
- What follows from it: The arcade MVS and CPS-1 boards, if wanted.

### 21. Game Boy line

- No.: 74 Game Boy; 91 Mega Duck; 120 Game Boy Color; 123 PocketStation; 134 Game Boy Advance.
- In Vitrine now: ARM architectures 2 and 3, without Thumb.
- New: SM83, Game Boy LCD and sound, mappers; ARM7TDMI with Thumb, GBA video.
- Size: medium for the Game Boy, small for Color and Mega Duck, large for the Advance.
- What follows from it: Super Game Boy; ARM7TDMI returns in PocketStation, DS, Dreamcast sound and the ARM toys.

### 22. Small LCD handhelds

- No.: 26 Microvision; 32 Select-A-Game; 50 Super Micro; 78 Gamate; 88 Supervision; 118 Game.com; 119 Dreamcast VMU; 121 Neo Geo Pocket; 124 WonderSwan; 128 Pocket Challenge V1, V2; 137 Pokémon mini; 139 GameKing.
- In Vitrine now: 65C02, Z80, AY-3-8910, V30, SN76489.
- New: TMS1100, HD38800 (with the LCD games), V30MZ, TLCS-900/H, SM8500, S1C88, LC8670, ST2204, and a screen for each.
- Size: small for most; medium for the WonderSwan and the Neo Geo Pocket.
- What follows from it: Pocket Challenge V2 from the WonderSwan; an LCD ghosting model serves all.

### 23. Atari Lynx

- No.: 75 Atari Lynx.
- In Vitrine now: 65C02.
- New: 65SC02 inside Mikey, Suzy, loader decryption.
- Size: medium: the blitter's bus timing.
- What follows from it: None shared.

### 24. CD-i

- No.: 86 CD-i.
- In Vitrine now: 68000 (a relative of the SCC68070), 68HC05, optical discs.
- New: SCC68070, SCC66470, MCD212, CDIC and CIAP, MPEG-1.
- Size: large: several boards, real-time disc sectors and film decoding.
- What follows from it: MPEG-1 also serves Video CD on Amiga CD32 and 3DO.

### 25. 3DO

- No.: 96 3DO Interactive Multiplayer.
- In Vitrine now: ARM.
- New: ARM60 at speed, Madam, Clio, DSPP, Opera discs.
- Size: large: the cel engine and the DSP; the best-known open code is not free, so MAME and documents are the base.
- What follows from it: None shared.

### 26. 68000 with custom chips: Jaguar and Super A'Can

- No.: **97** Jaguar; **111** Jaguar CD; 113 Super A'Can.
- In Vitrine now: 68000, 6502, optical discs.
- New: Tom, Jerry and their shared RISC processor; UM6618 and UM6619.
- Size: large for the Jaguar (bus contention and known chip faults that games rely on), medium for its CD and the A'Can.
- What follows from it: The A'Can shares only the 68000.

### 27. Toys on rare microcontrollers

- No.: 67 Etch A Sketch Animator 2000; 90 Picno, Picno 2; 108 Design Master Denshi Mangajuku; 114 Sawatte Pico; 130 Cybiko, Cybiko Xtreme; 133 P/ECE; 152 Monon Color.
- In Vitrine now: None.
- New: H8/300, H8S, H8/532, S1C33, and in some cases unknown parts.
- Size: medium each; the obstacle is information, not code.
- What follows from it: None shared, but the H8 processors are in many arcade boards.

### 28. Hitachi SH consoles with 2D hardware

- No.: 104 Saturn; 112 Loopy.
- In Vitrine now: 68000, optical discs.
- New: SH-1, SH-2, SCSP, VDP1 and VDP2, SCU DSP; the Loopy's video.
- Size: very large for the Saturn (eight processors that must keep step), medium for the Loopy.
- What follows from it: SH-2 is shared with the 32X; the SCSP leads to the AICA.

### 29. PlayStation

- No.: 106 PlayStation.
- In Vitrine now: Optical discs.
- New: R3000A, GTE, GPU, SPU, MDEC, CD controller.
- Size: very large: speed. Its rasteriser uses integers, so an exact software renderer obeys the project's rules.
- What follows from it: PocketStation; the PS2's IOP and SPU2.

### 30. Video tape, laser disc and odd disc players

- No.: 28 OMNI Entertainment System; 54 Halcyon; 59 VideoSmarts, ComputerSmarts, VideoPhone; 62 Action Max; 65 Video Challenger; 68 Family Driver; 69 Interactive Vision; 71 Terebikko; 94 LaserActive; 101 Playdia; 131 Nuon DVD players; 145 InteracTV; 156 Game Wave.
- In Vitrine now: Optical discs, uPD7759.
- New: Playing film from a digitised tape or disc as part of the machine; various unknown controllers.
- Size: small to large; the obstacle is that little is dumped.
- What follows from it: Mega LD needs the Mega-CD; the rest stand alone.

### 31. Consoles that are PCs or Macs

- No.: 89 VIS; **92** FM Towns Marty; 115 Pippin @WORLD, Atmark.
- In Vitrine now: 80286, 80386, EGA and VGA, YMF262, NuBus-era Mac chips; the FM Towns Marty is done.
- New: PowerPC 603, Pippin's chips; Tandy VIS video and remote.
- Size: medium for the VIS, large for the Pippin.
- What follows from it: PowerPC leads to the GameCube, Wii and PCI Power Macs.

### 32. Nintendo 64 family

- No.: 116 Nintendo 64; 125 Nintendo 64DD; 142 iQue Player.
- In Vitrine now: None.
- New: VR4300, RSP, RDP, cartridge chips, 64DD, the iQue's security.
- Size: very large: see "Special problems".
- What follows from it: 64DD small, iQue medium.

### 33. Dreamcast

- No.: 122 Dreamcast.
- In Vitrine now: Optical discs.
- New: SH-4 with floating point, PowerVR2, AICA, GD-ROM.
- Size: very large: see "Special problems".
- What follows from it: VMU; the NAOMI arcade board.

### 34. PS2, GameCube, Xbox and Wii

- No.: 129 PlayStation 2; 135 GameCube; 138 Xbox; 163 Wii.
- In Vitrine now: x86 to the 486.
- New: Emotion Engine and Graphics Synthesizer; Gekko and Flipper; Pentium III and NV2A.
- Size: very large each: see "Special problems".
- What follows from it: Wii follows from the GameCube.

### 35. TV toys on Sunplus, XaviX and Elan chips

- No.: 126 e-kara, e-pitch, Popira and TV games on XaviX; 144 Buzztime Home Trivia, Smart Cycle; 147 V.Smile; 148 XaviXPORT; 159 V.Smile Baby; 161 HyperScan; 164 ClickStart; 165 Vii, Wireless 60, Zone 60 and similar consoles on Sunplus chips.
- In Vitrine now: 6502.
- New: unSP and its versions, SPG200 and SPG280 video, XaviX and SuperXaviX, S+core 7.
- Size: medium for each chip family; each then opens dozens of toys. Large in total.
- What follows from it: V.Smile, e-kara, Vii, then V.Smile Baby, ClickStart, HyperScan.

### 36. ARM toys and small ARM handhelds

- No.: 127 Pixter; 136 GP32; 149 Juice Box; 154 Advanced Pico Beena; 155 digiBlast.
- In Vitrine now: ARM.
- New: ARM7 and ARM9 cores, Samsung S3C24xx and S3C44B0, LH79524, Sega's Beena chip.
- Size: medium each; the Samsung parts are shared.
- What follows from it: GP32, digiBlast and Gizmondo share the S3C24xx.

### 37. LeapFrog's and VTech's own chips

- No.: 132 LeapPad books and iQuest, Turbo Extreme and other LeapFrog learning books; 140 Leapster; 160 V.Flash.
- In Vitrine now: 8051.
- New: ARCompact, LeapPad sound controller, ZEVIO 1020.
- Size: large: no complete emulator exists to compare with.
- What follows from it: ZEVIO is also in the TI-Nspire.

### 38. ARM handhelds with an operating system

- No.: 141 N-Gage; 143 Zodiac; 153 Gizmondo; 157 GP2X; 168 Didj; 170 Zeebo; 172 Leapster Explorer; 173 MobiGo, MobiGo 2; 185 LeapTV; 199 epico.
- In Vitrine now: ARM.
- New: ARM9 and ARM11 with memory management, Pollux, i.MX1, GoForce, GeneralPlus parts.
- Size: large each: a phone-like machine that starts Linux, Symbian, Palm OS or Windows CE.
- What follows from it: Pollux serves Didj, Explorer, Wiz and Caanoo.

### 39. DS, 3DS, PSP and Vita

- No.: 150 Nintendo DS; 151 PlayStation Portable; 175 Nintendo 3DS; 177 PlayStation Vita.
- In Vitrine now: None.
- New: ARM946, ARM11, Cortex-A9, Teak DSP, Allegrex with VFPU, and four 3D engines.
- Size: very large each. The DS's 3D engine uses integers and fits the rules; the others do not by nature.
- What follows from it: DS after the GBA, 3DS after the DS.

### 40. High-definition consoles

- No.: 158 Xbox 360; 162 PlayStation 3; 180 Wii U; 182 PlayStation 4; 183 Xbox One; 189 Nintendo Switch; 192 PlayStation 5; 193 Xbox Series X and S; 200 Nintendo Switch 2.
- In Vitrine now: None.
- New: Cell, Xenon, Espresso, x86-64, ARM64, and full modern GPUs.
- Size: very large each: see "Special problems".
- What follows from it: Nothing smaller leads to them.

### 41. Consoles that run Android or Linux

- No.: 169 Dingoo A320, GCW Zero; 171 Pandora; 176 Xperia Play; 181 Ouya.
- In Vitrine now: None.
- New: Whole ARM or MIPS system-on-chip machines with closed GPUs.
- Size: very large each, medium for the Ingenic handhelds.
- What follows from it: Software often exists for other systems as well.

### 42. Homebrew and maker consoles

- No.: 146 XGameStation Micro, Pico; 166 Meggy Jr RGB, Hackvision, TVGO and other small AVR kits; **167** Uzebox; 184 Gamebuino; 186 Arduboy; 188 Pokitto; 190 PyBadge, PyGamer, Meowbit, PicoSystem, 32blit, Thumby; 196 Playdate; **197** Agon Console8; 201 GameTank.
- In Vitrine now: AVR, eZ80, 65C02; the Uzebox and Agon Console8 are done.
- New: Cortex-M0+, M4 and M7, Propeller, SX52, small LCD and OLED controllers.
- Size: small for Arduboy and GameTank, medium to large for the rest.
- What follows from it: Arduboy, Gamebuino and Meggy Jr share the AVR.

### 43. PCs, streaming boxes and online-only consoles

- No.: 174 OnLive; 179 CT510; 187 Steam Machine; 195 Steam Deck; 198 Nex Playground.
- In Vitrine now: None.
- New: Nothing a period-machine emulator could usefully model.
- Size: very large as machines; as a museum entry, a card and a text.
- What follows from it: None.

### 44. New boxes that run emulators or old cartridges

- No.: 178 Neo Geo X; 191 Evercade; 194 Atari VCS.
- In Vitrine now: All the consoles they copy.
- New: Presets, if wanted: their case and game list on the original console's core.
- Size: small as a preset, medium for the Evercade if its files can lawfully be read.
- What follows from it: Depends on the consoles above.

## 5. Special problems

These are facts for a decision. None of them removes a machine from the list.

**3D consoles and the rules for cores.** Vitrine's cores are deterministic, run in one thread, and keep platform-dependent
floating point out of anything that affects state.

- The PlayStation's and DS's 3D engines, and the N64's RDP, use integers. A software renderer can be exact, and gives the same
  frames everywhere. For the first two, one thread is a question of speed; ares, Mednafen and melonDS show that it can be done.
- An exact N64 RDP on the processor is slow. parallel-rdp gets the same bits from a GPU with integer compute shaders. That keeps
  frames the same on any machine that has them, but puts a graphics API inside a core.
- From the Dreamcast on, the machines use floating point in processor and GPU. Ordinary single precision add, multiply and divide
  give the same bits on x86-64 and ARM64 with fixed compiler settings. Estimates, fused operations, sine tables, and the PS2's
  arithmetic, which isn't IEEE, need software versions.
- The GPUs of the PS2, GameCube, Xbox, and all later consoles are drawn by a host GPU in every usable emulator. The frames then
  depend on the driver. Games on some of them read the picture back, so a driver difference can reach emulated state.
- Software renderers exist for the PS2, GameCube and Dreamcast in open projects. They use many threads and still run below full
  speed in many games (unverified: no measurements were made here).

**Recompilers.** An interpreter in one thread is enough up to about the PlayStation and Saturn. The N64, Dreamcast, PSP, and
later ones need generated host code for full speed, for both x86-64 and ARM64 now that Mac builds exist. macOS on Apple silicon
needs a permission in the signature for that. The PS3, Xbox 360, Wii U, and later add several processors that run at once, which
no emulator that was looked at does in one thread. These speeds are judgements; nothing was measured.

**Firmware and high-level emulation.** For the PSP, 3DS, Wii, Wii U, Vita, PS4, Xbox 360 and Switch, the emulators replace the
console's operating system with their own code and run the game's program on top. That shows the games, but not the machine's own
screens, and differs from how Vitrine's cores work now.

**Encryption keys.** Discs, cards or downloads are encrypted on the PS3, PS4, PS5, Xbox 360, Xbox One, Xbox Series, Wii, Wii U, 3DS, Vita,
Switch and Switch 2. PSP and DSi programs are encrypted or signed too. The keys come from a console or from published lists, and can't be
shipped or fetched. In February 2024 Nintendo sued the makers of yuzu in the US under the rules against getting round copy
protection; they settled in March 2024 for 2.4 million dollars and stopped, as did Citra. A settlement decides no point of law. A
museum display would have to ask the user for keys, or run only homebrew and decrypted dumps. Older, smaller schemes (Jaguar, Lynx,
7800, late Neo Geo, GP32) are solved within the emulators that exist.

**Still sold.** The Switch, Switch 2, PS5, Xbox Series, Steam Deck, Playdate, Evercade, Nex Playground and most maker consoles
were on sale when this was written, or were until very lately. The hobby projects publish what an emulator needs. The large makers don't,
and they act against emulators of what they sell. Experimental emulators of the PS5 and Switch 2 exist, and none was found
for the Xbox One's or Series' hardware.

**Online only.** OnLive only showed video from a server, and nothing of it can run now. Stadia and other cloud services had no
console of their own. The CT510, Zeebo, Ouya, Nex Playground and most Android consoles sold downloads, and what is left is what
people kept. The Satellaview's broadcasts survive only as flash-pack dumps.

**Not dumped, as far as was found.** Super Micro, Digi Casse, Halcyon, OMNI, Etch A Sketch Animator 2000, Game Wave, CT510,
LeapTV, the video-tape consoles other than Interactive Vision, ION and other disc toys; the inner ROMs of the LeapPad, Leapster
Explorer, Socrates keyboard and C2 Color; the Telstar Arcade's and other MPS 7600 chips. For these the first step is finding or
making a dump. For the ball games of 1972 to 1976 it is schematics.

**Film as part of the machine.** Action Max, Video Challenger, VideoSmarts, Terebikko, Family Driver and Interactive Vision
play a VHS tape, and LaserActive and Halcyon a laser disc. The core would need a video file kept in step with the frame. Raw
captures of a laser disc run to tens of gigabytes: 30 for a side of the LaserActive's, which Vitrine reads as it plays (`.mmi`). Interactive Vision hides data in the
picture, so an ordinary video file isn't enough.

**Large optical discs.** The optical code now reads CD images. DVD discs hold up to 8.5 GB, Blu-ray 25 to 100 GB. Compressed images
(CHD, and RVZ for GameCube and Wii) are common. They need new readers, and test sets of that size can't go to the build
machines.

**Boxes that contain other consoles.** The NES and Mega Drive minis, Flashback, Neo Geo X, Polymega, Atari 2600+, Analogue Pocket
and others run emulators or FPGA copies. Wikipedia's list of such consoles is long and still growing. Emulating one means
emulating an ARM Linux computer to run an emulator. Showing its case and game list with the original console's core is much less work.

**Steam Machine, Steam Deck and other PCs.** These run ordinary PC software and are current computers. A card in the launcher is
the only practical form.

**Left out, because no sale was found:** Atari 2700, Game Brain and Panther, Control-Vision, Konix Multisystem, the
Nintendo-Sony SNES-CD, Sega Neptune, Panasonic M2 as a console, WOWOW, Indrema, Phantom, Red Jade, Coleco Chameleon, and the
Intellivision Amico. The Soviet Krokha is unverified: made in small numbers. Prototype firmware exists for some.

**One rule for the whole list.** Each core needs test ROMs of our own that stand in for firmware, a model card from a free photograph, and a
known way to start its media. Free photographs are a real limit for the rarest consoles; none were looked up here.

## 6. All systems in order of first release

Where only the year is known, the system stands at the start of that year. Group numbers are those of section 4. Size is for that system once the group's earlier ones exist.

1. Magnavox Odyssey (Magnavox, by Sanders), 1972: group 1, small
2. Odyssey copies: Overkal (Inter Electrónica, Spain), Telematch (Argentina), Odyssee (ITT/Lorenz, Germany), 1973: group 1, small
3. Ping-O-Tronic (Zanussi), Videomaster Home TV Game, VideoSport MK2 and other discrete ball games, 1974: group 1, small
4. Odyssey 100 to 500 (Magnavox), Tele-Game ES 2201 (Philips), 1975: group 1, small
5. TV Tennis Electrotennis (Epoch), 1975: group 1, small
6. Home Pong, Super Pong and later (Atari, Sears Tele-Games), 1975: group 1, small
7. AY-3-8500 family consoles: Telstar, TV Fun, Binatone TV Master, Telejogo, BSS 01 and hundreds more, 1976: group 1, medium
8. Mattel, Coleco, Entex, Bandai, Tomy LED and fluorescent handhelds, Simon, Merlin, 1976: group 2, large
9. Other one-chip families: MPS 7600, TMS1955/1965, MM57100, SN76460, 1976: group 1, medium
10. Channel F (Fairchild; later Saba, Grandstand, Ingelen), 1976: group 3, small
11. PC-50x family (Soundic SD-050, Hanimex, Radofin and others), 1977: group 1, medium
12. Telstar Arcade (Coleco), 1977: group 1, medium
13. Video Mate TV Jack 1000 to 5000 (Bandai), TV Game System 10 and TV Block (Epoch), 1977: group 1, small
14. VideoBrain (Umtech), 1977: group 3, done
15. Studio II (RCA) and kin: MPT-02, Apollo 80, Mustang CM-1200, Sheen M1200, 1977: group 4, small
16. Color TV-Game 6, 15, Racing 112, Block Kuzushi, Computer TV Game (Nintendo), 1977: group 1, medium
17. Atari 2600 / VCS (Atari), 1977: group 5, medium
18. Champion 2711 (Unisonic), 1977: group 8, small
19. Game Machine (VTech), Ventana 4 in 1, 1978: group 3, small
20. M-1000 / MP1000 (APF), 1978: group 11, done
21. VC 4000 family: Interton VC 4000, Radofin 1292 and 1392, Acetronic MPU-1000, Database and about 25 more, 1978: group 6, medium
22. Visicom COM-100 (Toshiba), 1978: group 4, small
23. Bally Professional Arcade / Astrocade, 1978: group 14, done
24. Odyssey² / Videopac G7000 (Magnavox, Philips); Brazil, Japan later, 1978: group 7, medium
25. LK-3000, Quiz Wiz, K28 and other learning handhelds with cartridges, 1979: group 2, done
26. Microvision (Milton Bradley), 1979: group 22, small
27. Super Vision 8000 / TV Jack 8000 (Bandai), 1979: group 11, small
28. OMNI Entertainment System (Milton Bradley), 1980: group 30, small
29. Intellivision (Mattel); II, INTV; Intellivoice, Keyboard Component, ECS, 1980: group 8, medium
30. Game & Watch (Nintendo); Mini Classics, 1980: group 2, large
31. CreatiVision and clones (VTech), 1981: group 9, done
32. Select-A-Game (Entex), 1981: group 22, done
33. Tiger, VTech, Konami, Casio, Elektronika IM and other LCD games; Tamagotchi and kin (1996), 1981: group 2, large
34. Cassette Vision and Jr. (Epoch), 1981: group 12, done
35. Adventure Vision (Entex), 1982: group 7, done
36. Arcadia 2001 family: Emerson, Leisure Vision, Hanimex, Tele-Fever, Bandai Arcadia, Palladium and about 30 more, 1982: group 6, done
37. ColecoVision (Coleco); Splice Vision, CBS; Atari and Roller controllers, 1982: group 9, done
38. Atari 5200 SuperSystem (Atari), 1982: group 10, done
39. Vectrex (GCE, Milton Bradley); 3D Imager, light pen, 1982: group 13, done
40. My Vision KH-1000 (Nichibutsu), 1983: group 9, done
41. Pyuuta Jr. (Tomy), 1983: group 9, done
42. RX-78 Gundam (Bandai), 1983: group 14, done
43. Videopac+ G7400 (Philips), Jopac JO7400, 1983: group 7, done
44. Famicom / NES (Nintendo) and its licensed kin: Twin Famicom, Titler, AV, 1983: group 15, done
45. Othello Multivision FG-1000, FG-2000 (Tsukuda), 1983: group 9, done
46. SG-1000, SG-1000 II (Sega), 1983: group 9, done
47. Compact Vision TV Boy (Gakken), 1983: group 11, done
48. PV-1000 (Casio), 1983: group 14, done
49. Digi Casse (Bandai), 1984: group 2, small
50. Super Micro / PVS (Palmtex, HCS), 1984: group 22, small
51. Super Cassette Vision (Epoch; Yeno), 1984: group 12, done
52. Game Pocket Computer (Epoch), 1984: group 12, done
53. Bridge Companion (BBC, Heber, Unicard), 1985: group 9, done
54. Halcyon (RDI), 1985: group 30, medium
55. Sega Mark III / Master System; Korean and Brazilian models; SMS II, Handy Boy and later, 1985: group 16, done
56. Zemmix CPC-50 to CPG-120 (Daewoo), 1985: group 9, small
57. Dina / Personal Arcade (Bit Corp., Telegames), Pencil II kin, 1986: group 9, done
58. Famiclones: Micro Genius, Dendy, Pegasus, Subor, Phantom System, Dynavision and hundreds more, 1986: group 15, medium
59. VideoSmarts, ComputerSmarts, VideoPhone (Connor), 1986: group 30, small
60. Family Computer Disk System (Nintendo), 1986: group 15, done
61. Atari 7800 ProSystem (Atari), 1986: group 5, done
62. Action Max (Worlds of Wonder), 1987: group 30, small
63. Atari XEGS, 1987: group 10, done
64. Video Art (LJN), 1987: group 14, done
65. Video Challenger (Takara, Tomy, Bandai), 1987: group 30, small
66. PC Engine / TurboGrafx-16 (NEC, Hudson); CoreGrafx, Shuttle, GT and TurboExpress, LT, Duo, 1987: group 18, medium
67. Etch A Sketch Animator 2000 (Ohio Art), 1988: group 27, small
68. Family Driver / Video Driver (Sega, Tyco), 1988: group 30, small
69. Interactive Vision (View-Master Ideal), 1988: group 30, medium
70. Socrates (VTech), 1988: group 14, done
71. Terebikko (Bandai), See 'n Say Video Phone (Mattel), 1988: group 30, small
72. Mega Drive / Genesis (Sega) and variants: Mega Jet, Nomad (Oct 1995), Multi-Mega, TeraDrive, 1988: group 17, done
73. CD-ROM² / TurboGrafx-CD; Super CD-ROM², Arcade Card, 1988: group 18, medium
74. Game Boy (Nintendo); Pocket, Light, 1989: group 21, done
75. Atari Lynx (Epyx, Atari); Lynx II, 1989: group 23, done
76. SuperGrafx (NEC), 1989: group 18, small
77. C64GS (Commodore), 1990: group 10, done
78. Gamate (Bit Corp.), 1990: group 22, done
79. Game Master / Systema 2000 (Hartung), 1990: group 12, done
80. GX4000 (Amstrad), 1990: group 10, done
81. Neo Geo AES (SNK); the MVS arcade boards share it, 1990: group 20, done
82. Game Gear (Sega), 1990: group 16, done
83. Super Famicom / Super NES (Nintendo), 1990: group 19, done
84. Barcode Battler (Epoch); II (1992), 1991: group 2, small
85. CDTV (Commodore), 1991: group 10, done
86. CD-i (Philips; also Sony, LG, Bang & Olufsen), 1991: group 24, done
87. Mega-CD / Sega CD; WonderMega, X'Eye, Multi-Mega, 1991: group 17, done
88. Supervision (Watara; QuickShot, Hartung), 1992: group 22, done
89. VIS (Tandy, Memorex), 1992: group 31, done
90. Picno, Picno 2 (Konami), 1992: group 27, medium
91. Mega Duck / Cougar Boy (Welback), 1993: group 21, done
92. FM Towns Marty (Fujitsu), 1993: group 31, done
93. Pico (Sega; Majesco); Korean and Chinese models, 1993: group 17, done
94. LaserActive (Pioneer), Sega and NEC PACs, 1993: group 30, large
95. Amiga CD32 (Commodore), 1993: group 10, done
96. 3DO Interactive Multiplayer (Panasonic, GoldStar, Sanyo), 1993: group 25, done
97. Jaguar (Atari), 1993: group 26, done
98. Copera, Mixt Book Player (Yamaha), 1993: group 17, done
99. Super Game Boy (Nintendo); SGB2 1998, 1994: group 19, done
100. Neo Geo CD, CDZ (SNK), 1994: group 20, done
101. Playdia (Bandai), 1994: group 30, large
102. 32X (Sega), 1994: group 17, done
103. CPS Changer / Power System (Capcom), 1994: group 20, done
104. Saturn (Sega; Hitachi, Victor), 1994: group 28, done
105. PC-FX (NEC), 1994: group 18, done
106. PlayStation (Sony); PS one, 1994: group 29, very large
107. R-Zone (Tiger); SuperScreen, X.P.G., 1995: group 2, done
108. Design Master Denshi Mangajuku (Bandai), 1995: group 27, done
109. Satellaview (Nintendo), 1995: group 19, done
110. Virtual Boy (Nintendo), 1995: group 18, done
111. Jaguar CD (Atari), 1995: group 26, done
112. Loopy (Casio), 1995: group 28, done
113. Super A'Can (Funtech, UMC), 1995: group 26, done
114. Sawatte Pico (Sega), 1996: group 27, small
115. Pippin @WORLD, Atmark (Apple, Bandai, Katz), 1996: group 31, done
116. Nintendo 64 (Nintendo), 1996: group 32, very large
117. Sufami Turbo (Bandai), 1996: group 19, done
118. Game.com (Tiger); Pocket, Pocket Pro, 1997: group 22, done
119. Dreamcast VMU (Sega), 1998: group 22, done
120. Game Boy Color (Nintendo), 1998: group 21, done
121. Neo Geo Pocket; Color (Mar 1999) (SNK), 1998: group 22, done
122. Dreamcast (Sega), 1998: group 33, very large
123. PocketStation (Sony), 1999: done, core `pockstat`
124. WonderSwan (Bandai); Color (Dec 2000), SwanCrystal (Jul 2002), 1999: group 22, done
125. Nintendo 64DD, 1999: group 32, small
126. e-kara, e-pitch, Popira and TV games on XaviX (Takara, Hasbro, SSD), 2000: group 35, medium
127. Pixter (Fisher-Price, Mattel); Color (2003), Multi-Media (2005), 2000: group 36, medium
128. Pocket Challenge V1, V2 (Benesse), 2000: group 22, small
129. PlayStation 2 (Sony); PSX recorder (2003), 2000: group 34, very large
130. Cybiko, Cybiko Xtreme, 2000: group 27, medium
131. Nuon DVD players (VM Labs; Samsung, Toshiba, RCA), 2000: group 30, large
132. LeapPad books and iQuest, Turbo Extreme and other LeapFrog learning books, 2001: group 37, medium
133. P/ECE (Aquaplus), 2001: group 27, medium
134. Game Boy Advance (Nintendo); SP, Micro; e-Reader, Game Boy Player, 2001: group 21, done but for the last two
135. GameCube (Nintendo); Panasonic Q; Triforce boards, 2001: group 34, very large
136. GP32 (Game Park), 2001: group 36, medium
137. Pokémon mini (Nintendo), 2001: group 22, small
138. Xbox (Microsoft), 2001: group 34, very large
139. GameKing (Timetop); II, III (2005), 2003: group 22, small
140. Leapster (LeapFrog); L-Max, TV (2005), Leapster2 (2008), 2003: group 37, large
141. N-Gage; QD (Nokia), 2003: group 38, large
142. iQue Player (Nintendo, iQue), 2003: group 32, medium
143. Zodiac (Tapwave), 2003: group 38, large
144. Buzztime Home Trivia, Smart Cycle (2007), Jakks GameKey, Story Reader TV and other TV toys with cartridges, 2004: group 35, large
145. InteracTV (Fisher-Price), VideoNow Color and XP, DVD games, Hasbro ION (2005), 2004: group 30, medium
146. XGameStation Micro, Pico; HYDRA (Nurve, Parallax), 2004: group 42, medium
147. V.Smile (VTech); Pocket, Motion (2007), Cyber Pocket, PC Pal, 2004: group 35, medium
148. XaviXPORT (SSD), 2004: group 35, medium
149. Juice Box (Mattel), 2004: group 36, small
150. Nintendo DS (Nintendo); Lite, DSi (Nov 2008), 2004: group 39, very large
151. PlayStation Portable (Sony), 2004: group 39, very large
152. Monon Color (M&D, China), C2 Color and other Chinese learning handhelds, 2005: group 27, medium
153. Gizmondo (Tiger Telematics), 2005: group 38, large
154. Advanced Pico Beena (Sega Toys); TV Ocha-ken, Carbeena, 2005: group 36, medium
155. digiBlast (Nikko, Grey Innovation), 2005: group 36, small
156. Game Wave (ZAPiT), 2005: group 30, medium
157. GP2X (GamePark Holdings); F-200, Wiz (2009), Caanoo (2010), 2005: group 38, large
158. Xbox 360 (Microsoft), 2005: group 40, very large
159. V.Smile Baby (VTech), 2006: group 35, small
160. V.Flash / V.Smile Pro (VTech), 2006: group 37, large
161. HyperScan (Mattel), 2006: group 35, medium
162. PlayStation 3 (Sony), 2006: group 40, very large
163. Wii (Nintendo); Mini, 2006: group 34, large
164. ClickStart (LeapFrog), 2007: group 35, small
165. Vii, Wireless 60, Zone 60 and similar consoles on Sunplus chips, 2007: group 35, small
166. Meggy Jr RGB, Hackvision, TVGO and other small AVR kits, 2008: group 42, small
167. Uzebox, 2008: group 42, done
168. Didj (LeapFrog), 2008: group 38, medium
169. Dingoo A320, GCW Zero (2013) and other open handhelds for emulators, 2009: group 41, medium
170. Zeebo (TecToy, Qualcomm), 2009: group 38, very large
171. Pandora (OpenPandora), 2010: group 41, very large
172. Leapster Explorer (LeapFrog); LeapPad tablets (2011 on), Leapster GS, 2010: group 38, large
173. MobiGo, MobiGo 2 (VTech); V.Reader, Storio, InnoTab (2011), InnoTV, 2010: group 38, large
174. OnLive (OnLive), 2010: group 43, small
175. Nintendo 3DS (Nintendo); 2DS, New 3DS (Oct 2014), 2011: group 39, very large
176. Xperia Play (Sony Ericsson), 2011: group 41, very large
177. PlayStation Vita (Sony); PlayStation TV (Nov 2013), 2011: group 39, very large
178. Neo Geo X (Tommo), Game Gadget (Blaze) and other handhelds sold with an emulator, 2012: group 44, small
179. CT510 / iSec (eedoo, Lenovo), 2012: group 43, large
180. Wii U (Nintendo), 2012: group 40, very large
181. Ouya; GameStick (Nov 2013), MOJO (Dec 2013), Nvidia Shield (2013 on), Fire TV, Nexus Player, Forge TV (2015), 2013: group 41, very large
182. PlayStation 4 (Sony); Slim, Pro (2016), 2013: group 40, very large
183. Xbox One (Microsoft); S (2016), X (2017), 2013: group 40, very large
184. Gamebuino; META (2018), 2014: group 42, medium
185. LeapTV (LeapFrog), 2014: group 38, large
186. Arduboy (Arduboy Inc.); FX, 2015: group 42, small
187. Steam Machine (Valve and partners), 2015: group 43, very large
188. Pokitto, 2017: group 42, medium
189. Nintendo Switch (Nintendo); Lite, OLED, 2017: group 40, very large
190. PyBadge, PyGamer, Meowbit, PicoSystem, 32blit, Thumby (2022), ESP32 handhelds and other maker consoles, 2019: group 42, large
191. Evercade (Blaze); VS (2021), EXP, Super Pocket, Nexus (30 Oct 2026), 2020: group 44, medium
192. PlayStation 5 (Sony); Pro (Nov 2024), 2020: group 40, very large
193. Xbox Series X and S (Microsoft), 2020: group 40, very large
194. Atari VCS (Atari), Polymega (Playmaji), Atari 2600+ and 7800+, Analogue Pocket and other modern players of old cartridges, 2021: group 44, small
195. Steam Deck (Valve), ROG Ally, Ayaneo, GPD, Legion Go and other handheld PCs, 2022: group 43, very large
196. Playdate (Panic), 2022: group 42, large
197. Agon Console8 (Heber), 2023: group 42, done
198. Nex Playground (Nex), 2023: group 43, very large
199. epico (Sega Toys), 2024: group 38, large
200. Nintendo Switch 2 (Nintendo), 2025: group 40, very large
201. GameTank (Clydeware), 2026: group 42, small

## 7. Plan of action

Settled by the user on 27 December 2026: every console on the list, in order of first release, judged by accuracy, usability and
coverage. That another emulator already covers a machine, or that it is popular, is no reason to skip it or to do it first.

### Before the first console

1. The test ROMs that are still missing (`tests/roms/missing.txt`).
2. The open items of the current cores (`docs/backlog.md` and each machine's own document).

### The order

The order is section 6, from top to bottom, without the systems that are done. It was checked against the groups in section 4:
no system needs a part that first appears in a later one. A chip shared by a group is written for the group's earliest member, as
a device in `src/devices/`, with the later members in mind:

| First needed by | Part | Used again by |
|---|---|---|
| 4 to 7 | bat and ball chips, and a way to describe a console by its chip, controls and case | 9, 11 to 13, 16 |
| 8 | TMS1000, HMCS40, uCOM-4; a display drawn from a picture | 25, 26, 30, 32, 33, 84, 107 |
| 18 | CP1610 | 29 |
| 21 | 2636 | 36 (the 2637 is its relative) |
| 44 | 2A03, 2C02 | 58, 60, and the consoles on VT chips |
| 55 | the VDP's mode 4 | 72, 82, 57's later kinds |
| 66 | HuC6280, HuC6270 | 73, 76, 94, 105 |
| 72 | 315-5313 VDP | 87, 93, 94, 98, 102 |
| 74 | SM83 | 91, 99, 120, 134 |
| 102 | SH-2 | 104 |
| 105 | V810 | 110 |
| 106 | R3000A, SPU | 129 |
| 115 | PowerPC | 135, 163, 180 |
| 122 | ARM7TDMI (in the sound chip) | 123, 134, 150 and the ARM toys |

### Where it stops

The user, 28 December 2026: pause before the 2000s, with two exceptions. The work goes on in the list's order to No. 125 (the
64DD, 1999), then No. 134 (Game Boy Advance) and No. 151 (PSP), and stops there. Nothing else released in 2000 or later is
started.

Before a machine that needs a graphics card, a recompiler or threads (at least the Dreamcast and the PSP, perhaps the Nintendo 64
and the Saturn), the user is asked, with a proposal.

The user, later on 28 December 2026: the Nintendo 64 and the 64DD (Nos. 116 and 125) wait until every other console up to 1999 is
done, and are decided on then. No. 106 (PlayStation) is another worker's, and No. 123 (PocketStation) follows it.

### The stages

| Stage | Numbers | Years | What it is |
|---|---|---|---|
| 1 | 1 to 13, 16 | 1972 to 1977 | Ball games, LED handhelds, Channel F |
| 2 | 15 to 30 | 1977 to 1980 | Studio II, Atari 2600, VC 4000, Odyssey², Intellivision, Game & Watch |
| 3 | 32 to 43 | 1981 to 1983 | Cassette Vision, Arcadia, ColecoVision, 5200, Vectrex |
| 4 | 44 to 65 | 1983 to 1987 | Famicom, Super Cassette Vision, Master System, 7800 |
| 5 | 66 to 91 | 1987 to 1993 | PC Engine, Mega Drive, Game Boy, Lynx, Neo Geo, Super Famicom, CD-i |
| 6 | 93 to 121 | 1993 to 1998 | 3DO, Jaguar, Saturn, PlayStation, Virtual Boy, Nintendo 64 |
| 7 | 122 to 149 | 1998 to 2004 | Dreamcast to Xbox, Game Boy Advance, TV toys |
| 8 | 150 to 174 | 2004 to 2010 | DS, PSP, Xbox 360, PlayStation 3, Wii |
| 9 | 175 to 201 | 2011 on | 3DS and later |

### What each console needs before it is done

- The core rules in `CLAUDE.md`: a determinism test, a test ROM of our own that also stands in for the firmware, `parts()` for every
  model, a card, a start for each kind of media, a README for each device, and the licences of anything ported.
- Every named copy that differs in a way a player notices (its case, controls, colours or built-in games) as a model.
- Real software from each cartridge board or disc type it takes, run and looked at.
- A page of its own in `docs/`, with what is measured, what is taken from documents, and what is guessed.

### When a console has to wait

A system with no dump, no schematics or no way to run its media keeps its place in the list with a note of what is missing, which
also goes into `docs/wanted-media.md`. Work passes to the next number, and comes back when the missing thing turns up. The notes
of section 5 name the likely ones.

### Decisions

The user's answers of 27 December 2026. The first two are to be **asked again when the work gets there**.

| Question | Needed by | Answer |
|---|---|---|
| May a core use a graphics card, a recompiler or threads, or must it stay exact and in one thread? | 116, then 122 on | Yes (29 December 2026, for the N64). A core that needs a graphics card runs in both ways, in software and on the card, on Windows, Linux and macOS and on most cards; that part is designed apart from the cores. The recompiler is one shared component. The N64 comes first, with the 64DD |
| Are consoles whose games are encrypted in scope, with the user's own keys? | 158, 162, 163, 175 on | Possibly; ask again then |
| May our own code stand in for a console's operating system? | 151 on | Yes, as long as users have a way to supply the real one |
| Consoles still on sale | 189 on | No: too risky at present |
| Ball games, TV toys and LCD games: an entry for each product, or for each chip? | 3, 7, 8 | One core for each chip, a model for each product that differs |
| PCs, streaming boxes, mini consoles and other boxes that run emulators: a card and a preset, or nothing? | 174, 178 | Nothing: left out altogether (28 December 2026) |

**AccuracyCoin** stays out. Its author asks that Claude not use it, and the other NES tests don't carry that condition.
