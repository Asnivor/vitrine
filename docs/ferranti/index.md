<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Ferranti archive: document index

An index of the 169 documents in the **Ferranti Archives 2026** release (Sinclair-related
documents from Ferranti, the maker of the Sinclair ULAs, published by Happy Little Diodes). Each
entry records what the document actually contains, from a page-by-page inspection, so later work
can go straight to the right drawing.

- **The scans are not in the repository.** They live, gitignored, beside this file in
  `docs/ferranti/` (the release's "Ferranti Docs.xlsx" catalogue too). The release is for
  non-commercial, educational and archival use only; this index and the analysis in
  [`../ferranti-ula.md`](../ferranti-ula.md) are our own descriptions, and no drawing is reproduced.
- **Numbers** are the catalogue's (column D); file names are the release's. The catalogue's
  reference (`Project-Source-Format-Number`) and date are given as it states them. Where my
  inspection disagrees with the catalogue's description, the entry says so.
- **Tier** is the document's value to Vitrine: **A** informs the Spectrum 48K/128K emulation now;
  **B** covers hardware Vitrine may emulate later (ZX81/TS1000, ZX Printer, Interface 1 and
  Microdrive, Interface 2, Kempston disc interface, TS2068, memory boards); **C** is context
  (returns, production testing, correspondence, literature); **D** has no technical content.

## The most important documents

| No. | What | Why |
|---|---|---|
| 017, 018, 020 | 6C001 top-level gate-level logic (issues 2 and 3, and the Mk7 copy) | The Spectrum 48K ULA itself, gate by gate |
| 014, 108, 083 | Cell-macro sheets (6C001, 5C102, 7K010) | Define the flip-flop/latch primitives the logic sheets use |
| 070 | Hand-drawn block design of the Spectrum ULA, Nov 1981 | Counter chain with frequencies, fetch/latch blocks, the CPU clock stop, ROMCS without MREQ |
| 073, 077-081, 051 | Timing diagrams: video fetch cycle, counter waveforms, line and field timing, /INT | Exact fetch order, 312 lines, the 32-T-state /INT at counter line 248 |
| 094 | Handwritten description of the 5C102 test program | Plain-English description of contention, keyboard/EAR reads, border, MIC/LS levels, flash period |
| 091, 092 | 6C001 Membrain test-vector programs | Functional test sequences with cycle counts |
| 058, 059 | Ferranti/ITT reports on /RAS, R57 and refresh | How the Z80's /RFSH refreshes the lower 16K while the ULA tristates /RAS |
| 016, 076, 089, 109 | Y/U/V DAC cells with measured output voltages | Real colour levels for palette/composite work; MIC/LS/EAR pin levels |
| 022, 084, 085, 028, 030, 086, 034 | 7K010 (Spectrum 128) logic, cells, datasheet, pinout, change request | The 128K ULA: contention gating, refresh on A7, screen bank on A7 |
| 011, 102, 103, 105 | ZX81 ULA logic (2C158, 2C184, 2C210) and cells | A future ZX81 core |
| 106, 116, 117, 010, 012 | ZX Printer ULA logic, cells and printer circuit | A future ZX Printer |

## Microdrive and Interface 1 (folder 008)

### 001: 1 - Microdrive 2G007 April 28 1983 Schematic.pdf

- **Catalogue:** MD-FER-SCH-001; dated 1983-04-28; Schematic/Logic Diagram; Ferranti Presumably joint development with Sinclair; chip 2G007 (Microdrive).
- **Catalogue description:** Hand drawn ZX Microdrive ULA Schematic
- **Pages:** 1. **Tier:** B.
- **Contents:** Transistor-level (bipolar, analogue) schematic of the 2G007 Microdrive ULA: two identical read/write channels A and B (head amps, "SET I", Schmitt triggers, DATA A/B outputs), plus a small logic section (COMMS IN/CLOCK/R/W buffers, a D flip-flop giving COMMS OUT, gates producing the erase/write selects). Revision dates 29 Mar, 19 Apr, 22 Apr, 23 Apr '83. Hand-drawn, pen. Useful only for Microdrive emulation at signal level (COMMS daisy chain: clocked D flip-flop).

### 002: 2 - Interface 1 Bottom.pdf

- **Catalogue:** IF1-SIN-SCN-002; dated UNDATED; Image / Scan; Sinclair.
- **Catalogue description:** Scan of underside of assembled interface 1
- **Pages:** 1. **Tier:** B.
- **Contents:** Photocopy of an assembled ZX Interface 1 PCB, solder side ("ZX INTERFACE ONE", PCB issue 3B?). No circuit detail beyond track layout.

### 003: 3 - Microdrive 10 Jun 1983 Schematic.pdf

- **Catalogue:** MD-SIN-SCH-003; dated 1983-06-10; Schematic/Logic Diagram; Sinclair; chip Microdrive.
- **Catalogue description:** Hand drawn ZX Microdrive Schematic
- **Pages:** 1. **Tier:** B.
- **Contents:** Sinclair hand-drawn Microdrive schematic, 10 Jun 83: head board 512100 (2G007 IC1, 78M05, head coils, D1/D2 sensor), base PCB 512101 (motor driver Q1/Q2, micro switch = write protect, LED D5), edge connector pinout (COMMS IN/OUT, ERASE, COMMS CLK, R/W, DATA1, DATA2, 9V, WR PROT, 0V). Pencil note on gate numbering.

### 004: 4 - Microdrive 16 Sep 1983 Schematic.pdf

- **Catalogue:** MD-SIN-SCH-004; dated 1983-09-16; Schematic/Logic Diagram; Sinclair; chip Microdrive.
- **Catalogue description:** Digital Schematic of "ZX Microdrive Project"
- **Pages:** 1. **Tier:** B.
- **Contents:** The same Microdrive circuit redrawn neatly on a Sinclair Research drawing form, dated 16-9-83: 2G007 pin numbers (INA1/INA2/INB1/INB2, C1-C4, CLK 21, COMMS IN 22, DATA1 24, DATA2 19, R/W 23, COMMS OUT 20), connector pinout 1A-8B.

### 005: 5 - Interface 1 4 July 1983 Schematic A4.pdf

- **Catalogue:** IF1-SIN-SCH-005; dated 1983-07-04; Schematic/Logic Diagram; Sinclair; chip ZX Interface 1.
- **Catalogue description:** Hand drawn schematic of ZX Interface 1
- **Pages:** 1. **Tier:** B.
- **Contents:** Sinclair hand-drawn ZX Interface 1 schematic, 4 July 1983 (A4 copy): IC1 gate array (the IF1 ULA: RESET, DECODE, RX DATA, CTS, NET, TX DATA, DTR, ERASE, R/W, COMMS OUT/CLK, WR PROT, DATA 1/2, ROMCS EN), IC2 8K ROM, IC3 74LS260 (5-input NOR pair: the address decode from A0-A4/A3 etc. that pages the ROM), IC4 inverter oscillator with crystal, RS232 level shifting (Q1-Q6), NET socket pair, both edge connectors (Spectrum side and through-port).

### 006: 6 - Interface 1 4 July 1983 Schematic A3 With Pencil Notes.pdf

- **Catalogue:** IF1-SIN-SCH-006; dated 1983-07-04; Schematic/Logic Diagram; Sinclair; chip ZX Interface 1.
- **Catalogue description:** Copy of IF1-SIN-SCH-005 with pencil annotations
- **Pages:** 1. **Tier:** B.
- **Contents:** Same IF1 schematic, A3, with pencil additions: gate array marked "LA15-302", ROM marked "SCM 92880P"(?), crystal marked 9.6 MHz(?), pencil sketch of an extra switch/connection near the left edge.

### 007: 7 -Interface 1 4 July 1983 Schematic A3.pdf

- **Catalogue:** IF1-SIN-SCH-007; dated 1983-07-04; Schematic/Logic Diagram; Sinclair; chip ZX Interface 1.
- **Catalogue description:** Copy of IF1-SIN-SCH-005 in A3 size paper
- **Pages:** 1. **Tier:** B.
- **Contents:** Same IF1 schematic, clean A3 copy without pencil notes.

### 008: 8 - Microdrive Folder.pdf

- **Catalogue:** MD-FER-FOL-008; dated UNDATED; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** The physical folder which contained docs 001-009b
- **Pages:** 1. **Tier:** D.
- **Contents:** Photo of the brown folder "SPECTRUM - MICRODRIVE" that held 001-009b. No content.

### 009a: 9a - Interface 1 Polaroid 1.pdf

- **Catalogue:** IF1-SIN-POL-009a; dated UNDATED; Polaroid; Sinclair.
- **Catalogue description:** Polaroid of an assembled ZX Interface 1 circuit board (left hand side of device)
- **Pages:** 1. **Tier:** B.
- **Contents:** Polaroid of an assembled IF1 PCB (left part): RS232 D-connector (SK1), NET jacks SX2/SX3, resistor rows; board marked 8329.

### 009b: 9b - Interface 1 Polaroid 2.pdf

- **Catalogue:** IF1-SIN-POL-009b; dated UNDATED; Polaroid; Sinclair.
- **Catalogue description:** Polaroid of an assembled ZX Interface 1 circuit board (right hand side of device)
- **Pages:** 1. **Tier:** B.
- **Contents:** Polaroid of an assembled IF1 PCB (right part): edge connector, gate array with a "95" label, IC4, crystal can, "sinclair ZX INTERFACE ONE ISS4".

## ZX Printer and ZX81 ULA drawings (folder 013)

### 010: 1 - ZX Printer ULA 1026 Schematic.pdf

- **Catalogue:** PRN-FER-SCH-010; dated 1981-05-25; Schematic/Logic Diagram; Ferranti; chip 1026 (Printer).
- **Catalogue description:** ZX Printer ULA Logic Diagram (CAD)
- **Pages:** 1. **Tier:** B.
- **Contents:** Ferranti CAD drawing "ULA 1026", Dwg ULA 1026/2, issue 1 25.5.81 (ZX Printer ULA): transistor-level I/O cell circuits, not logic: photo (encoder) input with Schmitt type 3 and its comparator, motor speed RC with Schmitt type 1, paper input, D0 output, D7 tristate output, D6 output, motor output (ZAP output with 600 ohm -> 150 ohm), zap output, brake output, feed/clear input, A2//IORQ//WR//RD/D1/D2 input cells.

### 011: 2 - ULA-2C184 Logic.pdf

- **Catalogue:** ZX81-FER-SCH-011; dated 1981-04-07; Schematic/Logic Diagram; Ferranti; chip 2C184 (ZX81).
- **Catalogue description:** CAD logic diagram of ULA 2C184 silicon logic
- **Pages:** 1. **Tier:** B.
- **Contents:** Ferranti CAD logic diagram ULA-2C184 LOGIC, Dwg LD6532/ULA2C184/1, issue 1 7/4/81 (ZX81 ULA). Whole chip at gate level: D0-D7 inputs (PN11-PN27...), KB0-KB4 keyboard inputs, TAPE IN, oscillator, 8-bit shift register for the character bitmap, an 8-stage character/line counter (LINE-SYNC), frame sync, 3-level video output (sync/black/white), address outputs A0-A8 to the character ROM, ROM CS / RAM CS outputs, /NMI, /MREQ, /RD, /WR, /IORQ, /M1 inputs. Photographed in pieces and stitched.

### 012: 3 - ZX Printer Schematic.pdf

- **Catalogue:** PRN-SIN-SCH-012; dated 1982-03-02; Schematic/Logic Diagram; Sinclair/Ferranti; chip ZX Printer.
- **Catalogue description:** Hand-drawn ZX Printer hardware schematic
- **Pages:** 1. **Tier:** B.
- **Contents:** Sinclair hand-drawn "ZX PRINTER ELECTRONICS (2 MAR 82)": IC1 = printer ULA (pins: /RD 5, /WR 6, /IORQ 7, A2 8, D7 11, D6 9, D2 14, D1 13, D0 10), edge connector wire colours (28/18/16A/17A/15A/9B/1A/7A/6A/5A/4A), motor with Tr6 ZTX451? driver, encoder Tr9 photo-transistor/D3 LED, stylus drive Tr3-Tr5 from +50V (ZTX551/ZTX651), roller, power regulation (+10V nom, +5V), FEED button S1.

### 013: 4 -  ZX81 Folder.pdf

- **Catalogue:** ZX81-FER-FOL-013; dated UNDATED; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** Physical folder containing docs 010-013
- **Pages:** 1. **Tier:** D.
- **Contents:** Photo of a yellow Eastlight "Slimpick Wallet" folder labelled "ULA2C210 - ZX81" / "2C210 ZX81" (held 010-013). No content.

## Spectrum ULA 6C001 drawings (folder 019, "6C001 CIRCUITS")

### 014: 2 - ULA 6C001-2 Blocks 1 of 3 020383.pdf

- **Catalogue:** SPEC-FER-SCH-014; dated 1983-03-02; Schematic/Logic Diagram; Ferranti; chip 6C001 (Spectrum).
- **Catalogue description:** CAD silicon logic block diagram for ZX Spectrum ULA 6C001 (Dwg 6C001/2)
- **Pages:** 1. **Tier:** A.
- **Contents:** Ferranti CAD drawing ULA-6C001 (1 OF 3), Dwg LD6790/ULA6C001/2, issues 1 26/1/82, 2 ?/2/83, 3 2/3/83: the cell library macros used by the 6C001 logic, each drawn as gate-level NOR/NAND equivalents: toggle flip-flop (T), toggle flip-flop with synchronous reset, D-type latch "DC" with clear, D-type with N.E enable and synchronous reset (the counter cells "E N.E R"), set/reset latch, and a 4-input AND-OR selector. These define the primitives (T, DC, E/N.E) seen on the 6C001-1 logic sheets.

### 015: 3 - ULA 6C001-4 Blocks 270982.pdf

- **Catalogue:** SPEC-FER-SCH-015; dated 1982-09-27; Schematic/Logic Diagram; Ferranti; chip 6C001 (Spectrum).
- **Catalogue description:** CAD silicon logic block diagram for ZX Spectrum ULA 6C001 (Dwg 6C001/4)
- **Pages:** 1. **Tier:** A.
- **Contents:** Ferranti CAD drawing ULA 6C001, Dwg ULA 6C001/4, issue 1 27-9-82: transistor-level I/O cell circuits and which pins use each: crystal oscillator buffer (RTL1); emitter follower with 18K pull-up EF1 (inputs /MREQ, /IORQ, A14, A15, /RD, /WR, D0-D7); resistive pull-up non-inverting (/INT output); fast totem pole non-inverting (/CAS, /DRAMWE, /ROMCS outputs); open collector non-inverting (D0-D5... data out to CPU); fast tristate non-inverting (A0-A6, /RAS: DRAM address/RAS outputs); emitter follower with 18K pull-up variants EF2/EF3 (KB0-KB4 with 3V... emitter follower and 18K pull-up); tristate enable buffer (RTL2); emitter follower internal (A0? EF4); resistive pull-up inverting (CPU clock "ØCPU"); open collector inverting (D5? and KB0 "BLACK*"). Electrical, but tells which pins are open-collector (data bus drive) vs totem pole.

### 016: 4 - ULA 6C001-3 Blocks 150683.pdf

- **Catalogue:** SPEC-FER-SCH-016; dated 1983-06-15; Schematic/Logic Diagram; Ferranti; chip 6C001 (Spectrum).
- **Catalogue description:** CAD silicon logic block diagram for ZX Spectrum ULA 6C001 (Dwg 6C001/3)
- **Pages:** 1. **Tier:** A.
- **Contents:** Ferranti CAD drawing ULA 6C001, Dwg ULA 6C001/3, issue 4 15.6.83: transistor-level analogue cells: the Y (luma) signal DAC (resistor ladder summing BRIGHT(HL), RED, GREEN, BLUE, SYNC), the V signal (R-Y) ladder (RED*, GREEN*, BLUE*, BURST*, BURST*), the U signal (B-Y) ladder (BLUE*, GREEN*, RED, BURST), the crystal oscillator cell, and the TAPE/LS (EAR/MIC/speaker) pin cell: MIC and LS outputs and EAR input share one pin, with the input threshold network (the "issue 2/3" EAR/MIC behaviour). The resistor values give the relative luminance/chroma weights of each colour and BRIGHT.

### 017: 5 - ULA 6C001-1 Logic 101083.pdf

- **Catalogue:** SPEC-FER-SCH-017; dated 1983-10-10; Schematic/Logic Diagram; Ferranti; chip 6C001 (Spectrum).
- **Catalogue description:** Master CAD top-level logic diagram for ZX Spectrum ULA 6C001 (Dwg 6C001/1) Revision 3
- **Pages:** 1. **Tier:** A.
- **Contents:** Ferranti CAD logic diagram ULA-6C001, Dwg LD6790/ULA6C001/1, issues 1 26/8/82, 2 14/2/83, 3 10-10-83: the complete top-level gate-level logic of the 6C001 (the master drawing). A few red-pen marks (an inverter pair and a 4-inverter chain circled).

### 018: 6 - ULA 6C001-1 Logic 101083-2.pdf

- **Catalogue:** SPEC-FER-SCH-018; dated 1983-10-10; Schematic/Logic Diagram; Ferranti; chip 6C001 (Spectrum).
- **Catalogue description:** Copy of 017 with additional red pen markings identifying this as the schematic for mark 7 of the 6C001 ULA chip
- **Pages:** 1. **Tier:** A.
- **Contents:** Same drawing as 017 (issue 3, 10-10-83) titled in red "ULA-6C001 Mk7", with red notes: "These 2 gates added on Mk7 for ADSEL" (two inverters delaying ADSEL, the DRAM row/column address select) and "These 4 gates added on Mk7 for /CAS" (four inverters delaying /CAS). So 6C001-7 differs from earlier marks by DRAM timing delays only on this sheet. Folder margin marked "6C001".

### 019: 7 - 6C001 Circuits File.pdf

- **Catalogue:** SPEC-FER-SCH-019; dated 1983-02-14; Schematic/Logic Diagram; Ferranti; chip 6C001 (Spectrum).
- **Catalogue description:** Pre-Mark 7 CAD top-level logic diagram for ZX Spectrum ULA 6C001
- **Pages:** 1. **Tier:** D.
- **Contents:** NOT a logic diagram (sheet description is swapped with 020): photo of the brown folder labelled "6C001 CIRCUITS" (held 014-020).

### 020: 1 - ULA 6C001-1 Logic 140283.pdf

- **Catalogue:** SPEC-FER-FOL-020; dated UNDATED; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** Physical folder containing docs 014-019
- **Pages:** 1. **Tier:** A.
- **Contents:** NOT the folder (sheet description swapped with 019): the 6C001 top-level logic, Dwg LD6790/ULA6C001/1 at issue 2 (issue 1 26/8/82, issue 2 14/2/83), i.e. the pre-Mk7 version of 017/018. Gate-level; inspected in detail (see findings): pins PN39 OSC, PN38 /MREQ, PN37 A15, PN36 A14, PN3 /RD, PN2 /WR, PN33 /IORQ, PN19/20/23/24/26 KB0-KB4, PN18/21/22/25/27/29/30 D0-D6...; toggle counter A-H then synchronous counter I-S (pixel/column then line), T, U-X (flash); signals RASEXT, RASINT, CASEXT, CASINT1/2, ADSEL, N.AREF, VIDEN', N.VIDEN, N.VIDACC, INHIBIT 0 STOP, MREQ' and IORQ latches, LINE, N.INT, BURST, N.BLANK, N.SYNC, N.FIELD, VIDEN, N.B LATCH CLK, N.KBD, DRAM address mux outputs A0-A6 (PN5-PN10...). Note on sheet: "NB. RESET IS SYNCHRONOUS ON COUNTER FLIP-FLOPS". Hand-drawn "EXTRA DELAY" box added near the address mux.

## Spectrum 128 / ULA 7K010 (folder 037)

### 021: 1 - ZX Spectrum 128 Analogue 011185.pdf

- **Catalogue:** SPEC128-SIN-SCH-021; dated 1985-11-01; Schematic/Logic Diagram; Sinclair; chip Spectrum 128K.
- **Catalogue description:** Hand-drawn (pen) schematic of Spectrum 128K analogue circuit (2nd Issue)
- **Pages:** 1. **Tier:** B.
- **Contents:** Sinclair Research (MetaLab, Milton Hall) drawing "ANALOG CIRCUIT", project SPECTRUM 128, 24 May 1985, issue 1 24/5, issue 2 1/11: the 128K's video/sound analogue section: RGB DIN socket (6x 68R), TEA2000 PAL encoder (IC36) fed with R/G/B/BRIGHT, /CS (composite sync) and 8.8 MHz (XTAL1/2), UM1233 modulator (VHF option), 74S04 17.7345 MHz crystal oscillator (IC37) giving 17.7 MHz, MC1376 FM sound modulator (IC38) mixing ULA SOUND (68K) and GI SOUND (18K: the AY), dimensions of the L3/L4 coils.

### 022: 2 - ULA 7K010 Logic 040985.pdf

- **Catalogue:** SPEC128-FER-SCH-022; dated 1985-09-04; Schematic/Logic Diagram; Ferranti; chip 7K010 (Spectrum 128K).
- **Catalogue description:** Master CAD top-level logic diagram for Sinclair Spectrum 128K ULA 7K010
- **Pages:** 1. **Tier:** A.
- **Contents:** Ferranti CAD logic diagram "ULA 7K010 TOP LEVEL DIAGRAM" (Spectrum 128 ULA), issues 1 and 2 (dates small, sheet says 1985-09-04): gate-level. Visible blocks: inputs CLOCK (17.7 MHz?) divided; /MREQ, A14, A15, /RD, /WR, /IORQ...; MUX 1/MUX 2 "+VE SYNC" blocks; pixel/attribute latches "LATCHES"; KB0-KB4 and D0-D7; counters; outputs A0-A7 (DRAM address), /INT, /RAS, /CAS, /ROMCS?, "SPECIAL MULTIPLEX" block for VIDEO; RED/GREEN/BLUE/BRIGHT/CSYNC outputs (the 128 ULA outputs digital RGB to the TEA2000, not YUV).

### 023: 3 - ZX Spectrum 128 Logic 071185.pdf

- **Catalogue:** SPEC128-SIN-SCH-023; dated 1985-11-07; Schematic/Logic Diagram; Sinclair; chip Spectrum 128K.
- **Catalogue description:** Hand-drawn (pen) schematic of Spectrum 128K digital logic circuit (Drawing Revision 3)
- **Pages:** 1. **Tier:** B.
- **Contents:** Sinclair Research (25 Willis Road) "LOGIC CIRCUIT", project SPECTRUM 128, 23 June 85 (sheet says 7 Nov 85, rev 3): blueprint of the 128K digital board: Z80 (IC2), ROM (IC5), 7C ULA (IC1), DRAM banks, 74LS174 paging latch?, AY-3-8912?, keypad/RS232 drivers (TR13, TR15), regulator. Revision table: 1 "C23 added...", 2 "C134 added", 3 "TR13, TR10, R137-R140...". Faint blueprint, hard to read at preview size.

### 024: 4 - MC1376 Datasheet Undated.pdf

- **Catalogue:** SPEC128-EXT-DAT-024; dated UNDATED; Datasheet; External.
- **Catalogue description:** MC1376 integrated circuit datasheet page
- **Pages:** 1. **Tier:** B.
- **Contents:** One page from a D.A.T.A. book (p119, "8. CIRCUIT DRAWINGS"): Motorola-style application circuits B1375A, B1376A (MC1376 FM modulator, hand-labelled MC1376), B1382A, B1391A. Reference for the 128K's sound modulator.

### 025: 5 - TEA 1002 Datasheet Undated.pdf

- **Catalogue:** SPEC128-EXT-DAT-025; dated UNDATED; Datasheet; External.
- **Catalogue description:** TEA2000 Datasheet page
- **Pages:** 1. **Tier:** B.
- **Contents:** Mullard data book page 454 "VIDEO CIRCUITS": TEA1002 PAL colour encoder/video summer (pinout, block diagram) and TEA2000 PAL/NTSC colour encoder (description: 6-bit RGB input, 64 colours, gamma corrected; typical application). File title says TEA1002; the 128K uses the TEA2000.

### 026: 6 - TIMEX Spectrum 128 Logic 050386.pdf

- **Catalogue:** SPEC128-TMX-SCH-026; dated 1986-03-05; Schematic/Logic Diagram; Timex Dundee; chip Spectrum 128K.
- **Catalogue description:** Timex Dundee hand-drawn digital logic diagram for Spectrum 128K
- **Pages:** 1. **Tier:** A.
- **Contents:** Timex Dundee drawing 375-181001-03? "SPECTRUM 128 LOGIC CIRCUIT", 5 Mar 86, stamped PROVISIONAL, change list (01 first issue 17/2/86, 02 IC27 mod, 03 KB1/KB2 mod, membrane conn. mod. (GRAPH/CAPS LOCK), IC34 pin 4 was pin 9, R123 180K was 100R): full 128K digital schematic: Z80A (IC2), ROM IC5, IC29 1048? / IC30 LS157 address mux, IC27 ZX8401 (DRAM controller for the paged RAM), 4164 RAM IC15-IC22 and IC6-IC13, IC1 ULA, IC31 74LS174 (paging latch?), IC32 (AY?), IC33/34 1488/1489 RS232/keypad, keyboard membrane connection tables KB1/KB2 for every key, edge connector pinout, transistor configurations.

### 027: 7 - TIMEX Spectrum 128 Analogue 050386.pdf

- **Catalogue:** SPEC128-TMX-SCH-027; dated 1986-03-05; Schematic/Logic Diagram; Timex Dundee; chip Spectrum 128K.
- **Catalogue description:** Timex Dundee hand-drawn analogue circuit diagram for Spectrum 128K
- **Pages:** 1. **Tier:** B.
- **Contents:** Timex Dundee drawing 375-281001-02 "SPECTRUM 128 ANALOG CIRCUIT", 21/2/86, PROVISIONAL, "RESTRICTED INFORMATION"; change 02 5/3/86 (R101/R102 180R were 820R; IC36 pin 18 was pin 8): same circuit as 021 (TEA2000, 74S04 17.7345 MHz oscillator, MC1376, UM1233), with notes on Kony vs CSL crystal load capacitors and coil/socket views. ULA pins feeding the encoder: 21 R, 20 G, 23 VSYNC, 19 B, 22 BRIGHT, CS; 47/46 8.8 MHz.

### 028: 8 - ULA 7K010 Datasheet 090486.pdf

- **Catalogue:** SPEC128-FER-DAT-028; dated 1986-04-09; Datasheet; Ferranti.
- **Catalogue description:** Ferranti ULA 7K010 Datasheet printout with pencil annotations (5 pages)
- **Pages:** 5. **Tier:** A.
- **Contents:** Ferranti "ULA 7K010 CUSTOMIZED CML ARRAY", title VIDEO DISPLAY GENERATOR, 40-pin plastic DIL, VCC1 5V, VCC2 2V; issues 24/6/85, 26/9/85, 17/10/85, 9/4/86. 5 pages: p1 pin requirements by cell type (inputs: 3V5 emitter follower with 18K pull-up KB0-KB4; emitter follower with 18K pull-up /MREQ /WR /RD /IORQ A14 A15 VB D0-D7; 17 MHz clock input; Schmitt trigger EAR; outputs: resistive pull-up /INT, /CPU clock, R34 fast totem pole /CAS /DRAMWE /ROMCS BRIGHT BLUE RED GREEN /SYNC C; R34 fast tristate A0-A7 /RAS; R38 open collector D0-D7 (D0-D4, D6 ... I/O); special three-level output MIC/LS; 8 MHz differential outputs 8.86 MHz and /8.86 MHz); p2-p3 DC characteristics (ICC, VIL/VIH, IIL/IIH per pin group, VOL/VOH, MIC/LS levels, 8.86 MHz differential); p4 AC specification: clock waveform at pin 1 at 17.7345 MHz, T1/T2 min 0.46 Tp; p5 7K010 pinning arrangement (pin 1 CK, 2 /CAS, A0..., 13 VCC1 14 VCC2..., 40 GND, 47?...). Pencil notes on p3 ("P43 /ROMCS, WCAS?, 18 /DRAMWE...").

### 029: 9 - 7K010 Pencil Notes Undated.pdf

- **Catalogue:** SPEC128-FER-NOT-029; dated UNDATED; Notes; Ferranti.
- **Catalogue description:** Handwritten pencil notes on ULA 7K010 pinouts and electrical load calculations
- **Pages:** 1. **Tier:** B.
- **Contents:** Pencil on squared paper "7K010": pin load table: pins 4-11 D0-D7 load = 8x 4164 + (470R + PLA) = 8x10uA/7pF + (470R + TTL...); 42 /RAS = 8x4164 + (470R + PLA) + 2 STTL; 2 /CAS = 8x4164; 18 /DRAMWE = 8x4164; 41 /ROMCS = 680R + EPROM (CE) + O/P (1TTL). (So on the 128 board the ULA's D0-D7 drive the video DRAM bank through 470R series resistors - the same isolation as the 48K.) Note pins 4-11 here are D0-D7 but the later pinout has A0-A7 on 4-11: early pinning.

### 030: 10 - Letter Confirming Spec128 Pinning 051285.pdf

- **Catalogue:** SPEC128-FER-FAX-030; dated 1985-06-14; Fax/Correspondance; Ferranti.
- **Catalogue description:** Fax from (Ferranti) to Sinclair confirming ULA 7K010 pinouts for "Project Derby" (Later became the Spectrum 128K)
- **Pages:** 1. **Tier:** A.
- **Contents:** Telex/fax 14-JUN-1985 from Ferranti (MEC4020) to Sinclair Research: "PINNING ARRANGEMENT FOR ULA7K010 PROJECT DERBY" confirmed: 48 pins: 1 CK, 2 /CAS, 3 C, 4-11 A0-A7, 12 VB, 13 VCC2, 14 VCC1, 15 /RD, 16 /WR, 17 /INT, 18 /DRAMWE, 19 BLUE, 20 GREEN, 21 RED, 22 BRIGHT, 23 /SYNC, 24 D0, 25 KB0, 26 KB1, 27 D1, 28 D2, 29 KB2, 30 KB3, 31 D3, 32 KB4, 33 D4, 34 EAR, 35 /MIC/LS, 36 D5, 37 D6, 38 D7, 39 /CPU (clock), 40 /IORQ, 41 /ROMCS, 42 /RAS, 43 A14, 44 A15, 45 /MREQ, 46 4.43MHz (corrected by hand to 8 MHz), 47 8.86MHz, 48 GND. VB = video bank input (the screen select from the paging latch), C = composite/chroma? (pin 3).

### 031: 11 - Summary of 7K010 Returns from Sinclair 051285.pdf

- **Catalogue:** SPEC128-FER-MEM-031; dated 1985-12-05; Internal Memo; Ferranti.
- **Catalogue description:** Internal Ferranti Memo - "Summary of 7K010 MK5 returns from Sinclair"
- **Pages:** 1. **Tier:** B.
- **Contents:** Typed Ferranti memo 5 Dec 1985 "SUMMARY OF 7K010 MK5 RETURNS FROM SINCLAIR": 19 devices (date codes 8536, 8540) returned, all passed production test; 7 failed AC performance (devices with resistors > +20% of nominal fail on speed; IIL/ICC tests added); 3 failed on wrong border colours (functional failures; test program improved, issue 2 probe program released); 3 failed on the 8 MHz outputs; 6 no fault found. TV test fault descriptions: picture continually flashing black/white lines between each colour; some lines and characters black, random squares of colour; picture split into horizontal black/white bands; picture white. A sample of 36 bin-1 devices (8541, 8543) TV-tested: 2 failed (one's 8 MHz outputs worked at 1 MHz but not 8 MHz). Asks whether to reject resistors > +20% and whether a production TV test is needed.

### 032: 12 - Table of 7K010 Pins Undated.pdf

- **Catalogue:** SPEC128-FER-NOT-032; dated UNDATED; Notes; Ferranti.
- **Catalogue description:** Hand-drawn (pen) reference table of ULA chip pin assignments
- **Pages:** 1. **Tier:** B.
- **Contents:** Pen table on squared paper: 7K010 test-fixture pod mapping: CTL1 pod 0: /CPU 39, /RAS 42, /CAS 2, /DRAMWE 18, /RD 15, /WR 16, /MREQ 45, /INT 17, /IORQ 40, C/Q /CPU 39; ADDR pod 2: A0-A7 pins 4-11, C 3; DATA pod 4: D0-D7 (24,27,28,31,33,36,37,38), /ROMCS 41; CTL2 pod 5: RED 21, GREEN 20, BLUE 19, BRIGHT 22, /SYNC 23, A14 43, A15 44, VB 12 (EAR 34 and /MIC/LS 35 crossed out). Confirms the 030 pinout.

### 033: 13 - Magazine Scans.pdf

- **Catalogue:** SPEC128-EXT-MAG-033; dated 1985-11-01; Media Scan; External.
- **Catalogue description:** Scans of "Your Computer" magazine (November 1985 issue) featuring Investrónica 128 and Sinclair Enigma articles
- **Pages:** 5. **Tier:** C.
- **Contents:** Magazine scans, Your Computer November 1985: "SPECTRUM 128" news piece (Spanish Investronica 128, 128 comparisons box), "128 SCOOP!" (photos of the Investronica Spectrum 128 and keypad), a two-page "Spectrum 128" preview (blurred scan), and "SINCLAIR ENIGMA" scoop (rumoured next machine). Background only.

### 034: 17 - Fax Sinclair to Ferranti 7K010-5 Change Request 121185.pdf

- **Catalogue:** SPEC128-SIN-FAX-034; dated 1985-11-12; Fax/Correspondance; Sinclair.
- **Catalogue description:** Fax from (Sinclair) to Ferranti requesting modifications to ULA 7K010-5 and component lead times
- **Pages:** 1. **Tier:** A.
- **Contents:** Telex 85-11-12 11:22 from Sinclair to Ferranti (hand note "FAX TO MEC ATTN ..."): "WE WOULD LIKE TO MAKE TWO CHANGES TO THE 7K010-5 ULA. 1) INCREASE THE OVERLAP BETWEEN D AND E AT THE INHIBIT CLK STOPPING GATE TO REMOVE THE GLITCH ON CLK AT HIGH TEMPERATURES. 2) BRING P OUT ON A7 DURING RAS RATHER THAN ON A0 DURING CAS. THIS PROVIDES A 8 BIT REFRESH WHICH GIVES GREATER CHOICE OF RAM CHIP. N.B. VCC SHOULD BE BROUGHT OUT ON A0 DURING CAS, VB SHOULD STILL BE BROUGHT OUT ON A7 DURING CAS." EMULATION-RELEVANT: the 128K ULA's CPU clock stop (contention) is gated from its internal counter bits D and E; the ULA drives its own refresh counter bit P on DRAM A7 during RAS (refresh is 8-bit on 7K010-6+, 7-bit before: P was on A0 during CAS); VB (screen bank) is output on A7 during CAS (the column address), so the screen bank selects the DRAM column bit A7.

### 035: 19 - Notes on 7K010 Returns from Sinclair 111185.pdf

- **Catalogue:** SPEC128-FER-REP-035; dated 1985-11-11; Technical report/failure analysis; Ferranti.
- **Catalogue description:** 11-page hand/pen drawn laboratory failure analysis report on ULA chip returns from Sinclair
- **Pages:** 11. **Tier:** B.
- **Contents:** 11-page handwritten Ferranti lab report, 11 Nov 85, on 7K010 returns: 19 returns from Sinclair + 14 bin-1 from GEM = 33; summary (fail TV test 19, fail DC 6, fail function 9 (1 8 MHz, 8 program), fail speed 6, fail noise 1, good 11) with proposed fixes (tighten DC spec to +30%/+20%, add to function test program, TV test); graphs of resistor value vs ICC and max frequency vs normalised R / ICC; frequency test table (max frequency 19-27 MHz per device, 1-minute warm-up, 17.7 MHz needed); datalogs of ICC1/ICC2/ICC and nominal resistor per failing and passing device; fault descriptions per device A-I (won't reset at power-up; resets but vertical lines on border after first key pressed; crashed after 1 min; diode clamp missing from 8.8 MHz output); page 11 sketches of each failing device's TV picture (vertical bars, colour stripes, white bar, border stripes).

### 036: 21 - Polaroid of Oscilloscope Trace of 7K010-5.pdf

- **Catalogue:** SPEC128-FER-POL-036; dated UNDATED; Polaroid; Ferranti.
- **Catalogue description:** Polaroid photo of oscilloscope trace showing 7K010-E5 chip memory timing signals
- **Pages:** 1. **Tier:** A.
- **Contents:** Polaroid of an oscilloscope trace, labelled "7K010E5": /RAS, P7 (the address pin carrying P), /CAS at 2V/div, 20 ns/div: shows the row-address timing of the P refresh bit relative to /RAS and /CAS (about 60-70 ns RAS to CAS).

### 037: 22 - Spectrum 128K Folder Undated.pdf

- **Catalogue:** SPEC128-FER-FOL-037; dated UNDATED; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** Original physical storage folder for documents 021 through 036
- **Pages:** 1. **Tier:** D.
- **Contents:** Photo of a blue Eastlight Slimpick Wallet labelled "SPECTRUM 128K" (held 021-036). No content.

## Spectrum reports and memos (folder 064)

### 038: 1 - Report on visit to TIMEX 141184.pdf

- **Catalogue:** SPEC-FER-REP-038; dated 1984-11-14; Report; Ferranti.
- **Catalogue description:** Internal Ferranti report on visit to Timex Dundee
- **Pages:** 2. **Tier:** C.
- **Contents:** Typed Ferranti "REPORT ON VISIT TO TIMEX 14/11/84" (2 pages): agenda (procedure for analysing Timex failures, handling returned lots, incompatibility of Ferranti testing vs results, in-house procedures, date coding vs warranty claims, AQL/AOQL figures, failure analysis, Far East packaging plants, increased capacitance of the Spectrum+ keyboard); Timex return rates (failure was under 0.1%, now 1.4%), batch sampling, 12- vs 18-month warranty, Microvision testing, a crosstalk problem in the new membrane keyboard possibly in the ULA, Timex receiving 38K pcs of the AMI ULA.

### 039: 2 - MEMO Spectrum+ 6C001-7 Keyboard Failures 111184.pdf

- **Catalogue:** SPEC-FER-MEM-039; dated 1984-11-11; Memo/Report; Ferranti.
- **Catalogue description:** Internal Ferranti Memo - Report on returned 6C001-7 ULAs from Timex citing keyboard failures
- **Pages:** 2. **Tier:** C.
- **Contents:** Ferranti memo 11 Nov 84 "SPECTRUM 6C001-7 KEYBOARD FAILURES" (2 pages): five 6C001-7 devices rejected by Timex Dundee for keyboard faults since the Spectrum+ keyboard; table of devices by PCB issue (Issue 3 PCB old K/B, Issue 6A PCB new K/B) with failing K/B columns; the new keyboard is an 8x5 matrix with a 3-layer membrane of much higher capacitance (~100 pF on ULA K/B inputs, 3x the old) ; measured input thresholds of the five keyboard pins (pins 19, 20, 23, 24, 26: about 2.0-2.2 V, some U/S HIGH); devices 4, 5 with low thresholds plus the higher capacitance give a long pulse that causes keyboard read malfunction; Membrain tester drives inputs from open-collector TTL with 10K pull-up, so it missed these.

### 040: 3 - MEMO ULA6C001 Returns 211184.pdf

- **Catalogue:** SPEC-FER-MEM-040; dated 1984-11-21; Memo/Report; Ferranti.
- **Catalogue description:** Internal memo on ULA returns (see doc 039) and Membrain test station engineering modifications
- **Pages:** 1. **Tier:** C.
- **Contents:** Ferranti memo 21 Nov 84 "ULA6C001 RETURNS": 5 devices returned by Timex with keyboard faults (worse since the ZX+ keyboard): (A) input pins 23 and 24 shorted internally (not caught by the test program); (B) very low VIL on pin 24; (C) 3 devices with very high VIH on pins 25 or 27. New Membrain program rejects (A), a buffer board addition rejects (B) and (C).

### 041: 4 - TIMEX Spectrum ULA-7 Failure Analysis Keyboard Faults 071184.pdf

- **Catalogue:** SPEC-TMX-LET-041; dated 1984-11-07; Letter; Timex Dundee.
- **Catalogue description:** Urgent letter from Timex Dundee regarding ULA keyboard failures and Zehntel test rig rejection. Includes polaroids of oscilloscope traces.
- **Pages:** 4. **Tier:** A.
- **Contents:** Timex Corporation (Dundee) letter 7 Nov 1984 to Ferranti, Chadderton: "Spectrum ULA-7 Failure Analysis - Keyboard Faults" (2 copies + page 2 + Polaroids): two categories of keyboard failure since the ZX+ keyboard: (a) ICs showing columns of invisible keys permanently; (b) ICs showing wrong keys pressed in a column pair (e.g. pressing 7 could display V, J, 4, 6, R, F or C); the ZX+ keyboard's added capacitance increases signal rise times (from 330 ns to 500 ns approx.), so the ULA input may not reach a high level by the end of the scan output pulse; their Zehntel automated test station applies patterns to the input pins and does signature analysis of the data bus, sampling every 500 ns; Polaroids of keyboard input rise curves at 1V/200 ns for different devices. KEYBOARD READ TIMING: the ULA samples the KB inputs within ~500 ns of the scan (address line) going low.

### 042: 5 - Slot Test Results KB Rejects 151184.pdf

- **Catalogue:** SPEC-FER-REP-042; dated 1984-11-15; Technical data; Ferranti.
- **Catalogue description:** Printed "Slot Test Results" showing voltages and currents of 5 returned ULA chips
- **Pages:** 4. **Tier:** C.
- **Contents:** Printed Membrain "Slot Test Results K/B Rejects" 15-11-84 (4 pages): parametric datalogs (pin voltages in V, currents in uA/mA) for a standard device and five returned 6C001 devices (MX10 CDC016C001 LOTE), annotated Device 2-6.

### 043: 6 - Sinclair to Ferranti Clamp Circuit Proposal Letter 280183.pdf

- **Catalogue:** SPEC-SIN-LET-043; dated 1983-01-28; Letter; Sinclair.
- **Catalogue description:** Letter from Sinclair to Ferranti regarding 3 video clamp circuit modifications and NTSC ULA development
- **Pages:** 5. **Tier:** A.
- **Contents:** Sinclair Research letter 28 January 1983 to Ferranti Electronics (Microelectronics Centre, Hollinwood) with Polaroid (2 copies): encloses the clamp circuit Sinclair wants to use to remove the tuning pots; asks for half a dozen more NTSC Spectrum ULAs; asks that the modification (moving the colour burst signal, requested by David Karlin) made to the 6C001 PAL ULA also be implemented on the NTSC ULA. Attached: Polaroids of scope traces with notes (5K current on Y pin 14 ...; 6C current ... on Y o/p; VCC ...), and "CONFIDENTIAL" handwritten pages: alternative is to replace 47K with 15K (darkens picture slightly but acceptable), V = 5V - 15x0.207 = 1.9V; clamped reference to LM1889 for U and V; schematic of the clamp (BC184 transistors, U/V/Y); note on colour-burst time, collector base of the clamp transistor being forward biased by 300 mV, raising the U/V amplitude; PCB mod instructions (remove VR1, VR2, R38/R39, change C52/C53 to 150 pF, remove R40/R41/C36, LM1889 to +5V...).

### 044: 7 - MEMO Spectrum Iss 6A Memory Timing 071184.pdf

- **Catalogue:** SPEC-FER-MEM-044; dated 1984-11-07; Memo/Report; Ferranti.
- **Catalogue description:** Internal memo on Spectrum Issue 6A memory timing benchmarks across rival second-source gate arrays
- **Pages:** 2. **Tier:** A.
- **Contents:** Ferranti memo 7.11.84 "SPECTRUM ISS.6A MEMORY TIMING" (2 pages): three Issue 6A boards each with a new gate array (TEXAS CF70001, SIGNETICS PCF1306P, NORSEM? fela) replacing TTL ICs 3, 4, 23-26 (row/column address generation for the 16K and 32K RAMs); compared /RAS, A0, /CAS against an Issue 3 board with TTL; same 6C001 Mk7 ULA throughout; the A0 positive edge about 50 ns after /RAS falls is generated by the ULA; critical parameter is address set-up to /CAS tsu(CA) (Sinclair specified 5 ns min, Texas 4164 -5 ns); Texas array virtually identical to TTL, Signetics ~20 ns slower, Norsem over 30 ns slower (failed with faster Mk7 devices); a 74LS04 on the 6A board can add 2 gates of delay in the address-select or /CAS lines (links); p2: only one sample each at room temperature; the 32K RAM's address timing looks poor on all boards, especially the Norsem; a 180 pF capacitor hung on the /CAS line, presumably for delay, is poor design practice.

### 045: 8 - RASCAS Timing Annotated Polaroids.pdf

- **Catalogue:** SPEC-FER-POL-045; dated 1984-11-07; Photograph / Hardware Diagnostic Record; Ferranti.
- **Catalogue description:** Handwritten lab notes and Polaroid photos of oscilloscope traces showing timing differences observed and mentioned in 044
- **Pages:** 5. **Tier:** B.
- **Contents:** Pages of lab notes with Polaroids (Ferranti inter-works mail envelope, Applications Lab, Hollinwood): /RAS, A0, /CAS scope traces (2V, 10 ns/div?) for 1) Board A Issue 3 (TTL logic), 2) Board B Texas CF70001, 3) Board C Signetics PCF1306P, 4) Board D fela (Norsem?) array, 5) Board D with the 74LS04 out of circuit; plus "32K RAM timing" traces for TTL Issue 3, Texas, Signetics and fela (note 20 ns). The photographs for memo 044.

### 046: 9 - ZX8401 Specification 040584.pdf

- **Catalogue:** SPEC-SIN-DAT-046; dated 1984-05-04; Technical data; Sinclair (presumably).
- **Catalogue description:** Sinclair ZX8401 Integrated Circuit Datasheet (rev 3)
- **Pages:** 5. **Tier:** B.
- **Contents:** Sinclair "SPECIFICATION OF THE SINCLAIR ZX8401 INTEGRATED CIRCUIT", stamped 4 MAY 1984, revisions 0 (6 Mar 84) to 3 (24 Apr 84) (5 pages): the ZX8401 performs the display address multiplexer, 32K DRAM address multiplexer and 32K DRAM timing generator for the ZX Spectrum (Issue 6 boards: replaces the TTL); 40-pin plastic DIL pinout (VDD, VSS, DMA0-DMA6 display multiplexed address, MA0-MA7 multiplexed address 32K DRAM, A0-A15 CPU address, TS1-2 DRAM type select, DRASL, RDL, MREQL, WRL, CASL...); DC characteristics; timing (TCAR, TRAH, delay from WRL/RDL/A15 change to CASL, load capacitances; an optional external delay of 2 LS04 inverters and an R-C network may be needed to meet the minimum timing).

### 047: 10 - 6C011 MK3 MK4 Comparison 310784.pdf

- **Catalogue:** SPEC-FER-MEM-047; dated 1984-07-31; Report/Memo/Photograph; Ferranti.
- **Catalogue description:** Notes and oscilloscope Polaroids showing timing differences between MK3 and MK4 NTSC ULAs
- **Pages:** 2. **Tier:** B.
- **Contents:** Ferranti notes 31.7.84 "6C011 MK4" (NTSC ULA) Polaroids (device 1-3, 1.45V/15ns?) and "6C011 MK3 (for comparison)", with note: delays on Mk4 are not very different from Mk3; ... the delays measured on the Mk4 are similar to the 6C001 Mk7 version; a sample of 5 devices checked on the Timex test rig at room temp and 70 C all functional.

### 048: 11 - Spectrum ULA Timeline and Timex ULA Mod requests and internal MEMO 230983.pdf

- **Catalogue:** SPEC-FER-FAX-MEM-048; dated from 23/09/1983 to 22/05/1984; Fax/Correspondance and memo; Sinclair and Ferranti.
- **Catalogue description:** These were stapled together. A hand drawn tree/lineage of ULA types. A fax from Ferranti to Sinclair requesting confirmation of mods to the ULA mark 7, the confirmation received back from sinclair (also Fax) and an internal ferranti memo from later confirming the requirement to bring NTSC ULA timing up to that of PAL ULA mark 7
- **Pages:** 4. **Tier:** A.
- **Contents:** Four stapled pages: p1 hand-drawn ULA lineage "SPECTRUM UK PAL / USA NTSC": 5C102 -> (logic change) -> 5C112 -> (logic change) -> 5C114 (NTSC); 5C112 -> 6C version -> 6C001 (Mk3?) -> custom mods -> 6C001 Mk5 -> new R64 osc -> 6C001 Mk6 -> custom mod delays -> 6C001 Mk7; NTSC 6C011 Mk2 -> new R64 osc -> 6C011 Mk3 -> delays -> 6C011 Mk4. p2 Ferranti telex 23-SEP-1983 to Sinclair "RE ULA6C001": proposed mods: 1. /CAS signal line will have 4 inverters added (propagation delay +~10 ns at 25 C); 2. ADSEL signal line will have 2 inverters added; delay can increase by 1.7 at worst case; 25 engineering samples four weeks after confirmation. p3 Sinclair telex 83-09-29 (cc Timex): "THE 6C001 MODS AS PROPOSED 23.9.83 ARE AGREED." p4 memo 22 May 1984 "SPECTRUM ULA 6C011 NTSC VERSION": order received to bring the NTSC version timing up to the level of the ULA 6C001 Mk7; modify the current 6C011 and produce 25 samples. (So Mk7 = the 23.9.83 /CAS and ADSEL delay mods, matching the red notes on 018.)

### 049: 12 - TIMEX to Ferranti RASCAS Specs and ULA Mod Requests 240583.pdf

- **Catalogue:** SPEC-TMX-LET-049; dated 1983-05-23; Letter; Timex Dundee.
- **Catalogue description:** Letter from Timex Dundee to Ferranti outlining hardware memory timing specifications with hand drawn timing diagrams
- **Pages:** 3. **Tier:** A.
- **Contents:** Timex Corporation (Dundee) letter 24 May 1983 (received stamp 25 May 1983) to Ferranti Electronics, Oldham: "ZX SPECTRUM ULA MODIFICATION": encloses RAS/CAS timing specifications (fig. C); proposals: 1. move the derivation of VCC2 inside the 48-pin package (fig. D) to free pin 13; 2. include a transistor push-pull arrangement for the SPEAKER drive circuit (fig. E); 3. a Sinclair-instigated modification to the chroma bias circuitry of the video modulator using 1 ULA pin (pin 13); wants full production quantities by late 1983. p2 fig. C: pencil RAS/CAS/address timing with constraints (K1+3 > 25 ns, K2+3 > 23 ns, K1+15+K2+15 < 90 ...). p3 Timex engineering specification figures D (VCC1/VCC2 regulation for a 48-pin ULA) and E (speaker push-pull output from the ULA's SPKR pin, MIC pin) - for the TS2068 ("48 pin ULA").

### 050: 13 - 6C001-6 RASCAS Comparison Polaroids and Annotations 100883.pdf

- **Catalogue:** SPEC-FER-REP-050; dated 1983-08-10; Diagnostic Records; Ferranti.
- **Catalogue description:** 6C001-6 RASCAS memory timing comparison Polaroids and pencil annotations
- **Pages:** 3. **Tier:** B.
- **Contents:** Ferranti lab sheets 10.8.83 "6C001-6 No 1 / No 4, LOW R (2.8K)": Polaroids of /RAS, A0, /CAS for Issue 2 and Issue 3 PCBs, cold (tc 0 C) and hot (tc 70 C), and with 150 pF on /CAS (scale 2V, 10 ns/div). The DRAM timing margin study behind the Mk7 delay mods.

### 051: 14 - Typical System Timing RASCAS.pdf

- **Catalogue:** SPEC-FER-SCH-051; dated UNDATED; Technical Reference / Timing Diagram; Ferranti.
- **Catalogue description:** Hand-drawn (pen) timing diagram for internal memory requests
- **Pages:** 1. **Tier:** A.
- **Contents:** Hand-drawn (pen) "Typical System Timing (Internal Memory Request)" - KEY DOCUMENT: waveforms of the ULA counter bits A (7 MHz), B, C, D, E (each half the frequency of the previous), /RAS, /CAS, DLATCH, ALATCH, INH(phi) STOP and 14 MHz; /RAS low for one 'C' period with two /CAS pulses (page mode: first column address = display byte, second = attribute byte), DLATCH pulse at the end of the first /CAS and ALATCH at the end of the second; the sequence repeats; INH(phi) STOP goes high later in the sequence (CPU clock stopped during the fetch window). Lower half: DRAM timing diagram (DATA, /RAS, /CAS, ADDR) and table: tRCD 20/50 ns, tCAC 100, tASR 0, tASC -10, tRAH 20, tCAH 45, tOFF 40 max, tCP 60, tRP 100; pencil: "low time 5C - 180 & 210, 6C - 200", "35 ns / half clock", "x12 = 420". Shows the order of ULA memory fetches per 8 pixels and when the CPU clock is inhibited.

### 052: 15 - Pencil RASCAS Timing Notes.pdf

- **Catalogue:** SPEC-FER-NOT-052; dated UNDATED; Technical Reference / Timing Diagram; Ferranti.
- **Catalogue description:** Pencil drawn notes on memory timing
- **Pages:** 1. **Tier:** B.
- **Contents:** Pencil timing study of 4116 (150 ns) DRAM: /RAS low tRAS 450, tRCD 40-42, LS157 output row->column address (t157), /CAS 200 ns twice with 70-90 ns between, 125 ns RAS precharge; tRAH row address hold 20 ns min (NEC); 74157 select-to-output delays (National, Signetics, TI LS157/L157/S157/ALS157); max delay CAS tx = 450+125-20 = 555; CAS = 42+200+90+20+tx, tx = 23 ns max. (Timing of the 48K's upper-RAM multiplexer.)

### 053: 16 - Pencil Schematic.pdf

- **Catalogue:** SPEC-FER-NOT-053; dated UNDATED; Technical Reference / Timing Diagram; Ferranti.
- **Catalogue description:** Pencil drawn schematic
- **Pages:** 1. **Tier:** C.
- **Contents:** Pencil sketch: a tuned circuit (10 uH coil, trimmer, 15K) with varicap diode (706?) modulated by AUDIO through a 100K pot and 10 uF, output 15K + 22 pF to "BASE TR2", connections to P15, P16, P5 (0V): an FM sound modulator idea (sound on the TV carrier).

### 054: 17 - TIMEX Mods Pen Notes 020683.pdf

- **Catalogue:** SPEC-FER-NOT-054; dated 1983-06-02; Notes; Ferranti.
- **Catalogue description:** Pen notes on "Timex Mods"
- **Pages:** 3. **Tier:** B.
- **Contents:** Pen notes 2.6.83 "TIMEX - MODS" (3 pages): (1) 4116 RAM change to 4164 (16K) - 8x6? address lines, add A7, "Timex to confirm the details"; (2) clock O/P; (3) RAS, CAS, W strobe for 32K; (4) delete VCC2; (5) piezo speaker O/P. Options: implement (1), (2), (4) in 12 weeks (40 pin); option 2: 48 pin, new 7C array with extra cells, +80%/-30%, unit cost ~ £3.50; option 3: 68 pin ... p2 "but not the RAS, CAS gate 18 weeks; 5000 samples ... 100K quantity". p3 pin budget for a Timex ULA: address 16, RFSH, data 8, UVY 3, 2G 2 +5V 4, OSC 1, MIC 1, 2 SPKR 2, K/B 5, phiCPU 1, /INT /IORQ /MREQ /RD /WR /DRAMWE /ROMCS /CAS /RAS 9, 8 address, 4-48K, 48K address, RAM type, chroma bias, total ~72; "RGB as alternative". (Early planning of the Timex TS2068 ULA.)

### 055: 18 - Pen Schematic.pdf

- **Catalogue:** SPEC-FER-NOT-055; dated UNDATED; Notes; Ferranti.
- **Catalogue description:** Pen schematic
- **Pages:** 1. **Tier:** C.
- **Contents:** Blue pen circuit sketch: an output stage from an LSTTL pin through 1K and capacitor into a transistor level shifter (Vcc-VBE / Vcc-2VBE levels, ON/OFF, 100 ohm, 2K), notes "750 4.5K". Interface/clamp circuit study; context unclear.

### 056: 19 - Engineering Instruction Amendment 6C001 in Iss two 260583.pdf

- **Catalogue:** SPEC-SIN-FAX-056; dated 1983-05-26; Letter; Sinclair.
- **Catalogue description:** Fax from Sinclair to Ferranti regarding using 6C001 ULAs in Issue 2 PCBs and the corresponding amendments to the engineering instruction "spectrum 309"
- **Pages:** 1. **Tier:** C.
- **Contents:** Sinclair telex 83-05-26 16:06 to Ferranti: "ENGINEERING INSTRUCTION/SPECTRUM 309 (AMENDMENT NO 1)", product ZX Spectrum: formalises use of the 6C001 ULA in Issue 2 PCBs: component values: PCB issue 2 with 5C112: R47 2020R(?), R49 8K2, R56 220, R63 220; issue 2 with 6C001: R47 1K, R49 10K, R56 470, R63 470; issue 3 with 6C001: R47 1K, R49 10K, R56 1K, R63 1K. Issue 2 with 5C112 also works with the 6C001 values but may affect setting up.

### 057: 20 - 5C112-2 Timex Returns 220283.pdf

- **Catalogue:** SPEC-FER-NOT-057; dated 1983-02-22; Notes; Ferranti.
- **Catalogue description:** Pen notes on Timex rejected chips (5C112-2)
- **Pages:** 3. **Tier:** B.
- **Contents:** Pen notes 22/2/83 "5C112-2 TIMEX RETURNS" (3 pages): per-device retest log (time on/off, result) on an issue-2 Spectrum board with R57 out ("R57 OUT, JUMPERS ISSUE TWO PCB"): almost all OK; some notes (crashed, symbol shift U/S, slight noise); p2 5C112-3 ICC/ICC2 table per device (current mA, internal resistor kOhm), "16 & 21 = 20.8K"; p3 checklist (won't load, garbage on screen when loading, garbage on switch on, prog crash...), "28 tested + faults, tested with Timex TV now on ISS2 board".

### 058: 21 - MEMO 5C112-2 Returns Report.pdf

- **Catalogue:** SPEC-FER-MEM-058; dated UNDATED; Memo/Report; Ferranti.
- **Catalogue description:** Report with polaroids on Timex-rejected chips
- **Pages:** 6. **Tier:** A.
- **Contents:** Ferranti "COMPANY CONFIDENTIAL" memo "TIMEX 5C112-2 RETURNS (Date Coded 8301)" (6 pages, with Polaroids 5C112 /RAS, A0, /CAS at 2V/div, 20 ns/div): 45? 5C112-2 devices from Timex Dundee (from a batch of 1?? on their incoming test); Ferranti tests on both a Spectrum board and Membrain; retest of 43 devices on an Issue 2 board with R57 out: keyboard fault, program crash, poor speaker, poor colours. PAGE 2 (important): diagram ULA /RAS (pin 35) -> R32 100R -> two LS157s; ULA /RAS also -> 4116 /RAS (16K lower RAM) and -> R57 300R -> Z80 /RFSH (pin 28). Text: the /RAS signal for the 16K RAMs is normally generated by the ULA; the Z80's /RFSH goes low during an opcode fetch cycle; during this period the ULA normally switches its /RAS output to the HIGH IMPEDANCE state and hence the /RAS input to the memories is pulled low via R57 from /RFSH; the Z80 puts the refresh address on the lower 7 address bits, strobed into the memories by the falling /RAS; refresh within 2 ms at normal clock speed. Deficiency: /RFSH goes low some time before the ULA's /RAS goes high-impedance, giving a step instead of a clean edge (Polaroid /RAS vs /RFSH, 100 ns/div). Pages 3-4: the Z80 must also drive the RAM input capacitance (~300 pF) through R57, slow edges; minimum VIH 2.7 V spec vs 2.0-2.5 V seen; resistor value R57 variation; Sinclair recommended R57 be left out (so the lower RAM is refreshed only by the video fetches); NOTE: a directive needed on whether R57 is in or out on TV test boards. EMULATION-RELEVANT: lower-16K refresh (and the I-register 'snow' effect) is the Z80 /RFSH acting as /RAS on the lower DRAM while the ULA tristates /RAS.

### 059: 22 - Report and Recommended Actions Ferranti to TIMEX - RAM Timing Issues and Dispute.pdf

- **Catalogue:** SPEC-FER-REP-059; dated 1983-02-07; Letter - Report regarding Technical Dispute; Ferranti.
- **Catalogue description:** Letter - Report and Recommended Actions Ferranti to TIMEX - RAM Timing Issues and Dispute
- **Pages:** 6. **Tier:** A.
- **Contents:** Ferranti "CUSTOMER REPORT" (handwritten, URGENT, re Timex Corporation, Hunter Road, Dundee) plus ITT Semiconductors inter-office memorandum 27th January 1983 "SINCLAIR SPECTRUM" (6 pages): ITT supplying memories for the Spectrum would only guarantee them for 2 ms max refresh with R57 taken out; problem: when a program executes, memory is corrupted giving spurious characters on screen and program crash; signal integrity: /RAS has a poor '1' level and poor edges; the /RAS line is tristated by the ULA for part of the time and driven via R57 from /RFSH; possible solutions (TTL gate on the ULA /RAS output; remove R57; emitter follower buffer; delay /MREQ into the ULA so it extends /RAS...); the real problem appears to be that /RAS pre-clocks the row address: the Z80 sets the addresses just before /RAS goes low, and the point in time at which the ULA /RAS output is switched to tristate is connected with the /MREQ signal; delaying /MREQ into the ULA delays /RAS during the cycles where /RFSH takes over. Circuit sketches of the proposals (74S02 buffers, 330R).

### 060: 25 - TIMEX USA and Portugal 2C184-210 Returns Summary 090283.pdf

- **Catalogue:** SPEC-FER-REP-060; dated 1983-02-09; Notes; Ferranti.
- **Catalogue description:** Summary of Timex and Portugal 2C184 returns
- **Pages:** 3. **Tier:** C.
- **Contents:** Pen tables 9-2-83 "TIMEX USA 2C184/210 RETURNS SUMMARY" (categories: good units pass everything; pass all except GEM ZX81 at 70 C; pass test but fail in ZX81 when warm; marginal; blown up by overvoltage; pass production test but don't work in ZX81; probably never worked), per-device results table, and "PORTUGAL ULA 2C184/210 RETURNS" (9 MEC failures from a sample of 20 out of 3150 from 24K units; blown up by Timex, temperature failure, assembly failure, faulty logic, good after repairing broken pin). ZX81/TS1000 ULA returns.

### 061: 26 - Sinclair Timex Ferranti Meeting Agenda 110283.pdf

- **Catalogue:** SPEC-???-AGN-061; dated 1983-02-11; Agenda; UNKNOWN.
- **Catalogue description:** Printed agenda of meeting between Sinclair, Timex and Ferranti
- **Pages:** 1. **Tier:** C.
- **Contents:** Typed agenda "SINCLAIR, TIMEX, FERRANTI MEETING 11.2.1983" on manufacturing problems at Timex: 1) ULA5C112 Spectrum at Timex Dundee (pen: 48 rejects), 2) ULA2C184/210 ZX81 at Timex Dundee (50 rejects), 3) ULA2C184/210 TS1000 at Timex Portugal (24K from batch 547K), 4) ULA2C184/210 TS1000 USA customer returns, 5) ULA2C184/158 rescreened devices held by Ferranti.

### 062: 27 - Pen notes Possibly Regarding RASCAS issues.pdf

- **Catalogue:** SPEC-FER-NOT-062; dated UNDATED; Notes; Ferranti.
- **Catalogue description:** Pen notes with some technical content
- **Pages:** 1. **Tier:** C.
- **Contents:** Short pen notes: "R57 IN / C54 OUT. 100pF RAS OUT. NO INFO. NO TEST ROM. SOUND OK (SHORT ON PIN?). CLOCK MOD IN." (board configuration notes from the 1983 RAS/refresh investigation).

### 063: 28 - ULA2C000 and 5C000 Specfications.pdf

- **Catalogue:** GEN-FER-SCH-063; dated UNDATED; Technical Datashneet; Ferranti.
- **Catalogue description:** Scan of ULA2C000 and 5C000 technical information
- **Pages:** 5. **Tier:** A.
- **Contents:** Five pages from Ferranti ULA data (ULA2C000/5C000 and 6C series): p1 "TABLE 2.1 ULA2C000/5C000 GATE DELAYS" (ns typical at 25 C by fan-in 1-8 and fan-out 1-6, for single (R), double (R/2) and treble (R/3) current source gates); p2 "GATE DELAYS" for 6C (fan-out up to 12); p3 matrix cell layout and organisation/component values (array 33 x 30 cells, chip size 203 x 180 mil, R11/R12 3.0K, current source R 3.0K, 64 peripherals, 64 bond pads, peripheral resistors 400R-5K...); p4 peripheral cell layout; p5 electrical and dynamic characteristics (VCC 4.5-5.5 V, VIH/VIL, IIH/IIL for TTL/emitter follower inputs, VOH/VOL, IOL, ICC "1000 active gates + 40 peripheral cells"). These are the CML/bipolar uncommitted-logic-array families the ULAs were built on. The "R/2" and "R/3" annotations on the logic sheets are these current-source (speed) grades.

### 064: 29 - Spectrum Reports and Memos folder.pdf

- **Catalogue:** SPEC-FER-FOL-064; dated UNDATED; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** Physical folder that contained docs 038 - 063
- **Pages:** 1. **Tier:** D.
- **Contents:** Photo of the yellow/brown folder "SPECTRUM REPORTS + MEMOS" (held 038-063). No content.

## Spectrum hardware (folder 082)

### 065: 1 - Comparison of 6C-5C001 RAS CAS Timing Polaroids.pdf

- **Catalogue:** SPEC-FER-POL-065; dated UNDATED; Polaroids; Ferranti.
- **Catalogue description:** Original polaroids showing oscilloscope traces of 6C and 5C001 memory timing
- **Pages:** 3. **Tier:** A.
- **Contents:** Inter-works mail envelope "Comparison of 6C - 5C001 RAS/CAS timing" with Polaroids and their labels: 5C112-3 (8320), 6C001-3, (5C?) ... scope traces of /RAS, A0, /CAS (2V, 10 ns/div) comparing 5C and 6C ULA DRAM timing.

### 066: 2 - 6C001-6 Low and Material Polaroids.pdf

- **Catalogue:** SPEC-FER-POL-066; dated UNDATED; Polaroids; Ferranti.
- **Catalogue description:** Original polaroids showing oscilloscope traces of 6C001-6 ULA
- **Pages:** 3. **Tier:** A.
- **Contents:** Inter-works mail envelope "6C001-6 low R material" with four labels (Iss 2 PCB / Iss 3 PCB, 6C001-6 No 1 / No 4, Low R (2.8K), 10.8.83) and four Polaroids: the originals of the 050 traces.

### 067: 4 - ZX Spectrum Keyboard Layout Pen and Pencil.pdf

- **Catalogue:** SPEC-FER-SCH-067; dated UNDATED; Notes; UNKNOWN; chip Spectrum Keyboard.
- **Catalogue description:** Pencil schematic of a zx spectrum keyboard with some notes
- **Pages:** 1. **Tier:** B.
- **Contents:** Pencil/pen (red and green) "ZX SPECTRUM KEYBOARD (REAR VIEW)" on squared paper: matrix wiring of the 40 keys to KB2 (8-way ribbon, address lines A8-A15) and KB1 (5-way ribbon, data D0-D4), with a table mapping KB1 1-5 and KB2 1-8 to DIL pin numbers. Same as 110.

### 068: 5 - Spectrum Issue 2 Schematic Pencil Notes 1982.pdf

- **Catalogue:** SPEC-SIN-SCH-068; dated UNDATED (1982); Schematic; Sinclair; chip Spectrum Issue 2.
- **Catalogue description:** Hand drawn schematic of ZX Spectrum Issue 2 with some pencil notes
- **Pages:** 1. **Tier:** B.
- **Contents:** Sinclair Research (c) 1982 hand-drawn ZX Spectrum Issue 2 schematic with pencil notes: IC1 "G.Ex." (the ULA) with all pin numbers (phiCPU, INT, MREQ, IORQ, RD, WR, A14, A15, A0-A6, RAS, CAS, DRAMWE, ROMCS, D0-D7, KB, EAR/MIC (pin 28 MIC/TAPE), OSC, VCC1/VCC2, U/V/Y), IC2 Z80 CPU, IC3/IC4 74LS157 address multiplexers, IC5 ROM HN613128P (pencil), IC6-IC13 4116 RAM (pencil "4116 150 ns NEC"), LM1889 (IC14) PAL modulator chroma, TR1/TR2 video, regulators; pencil mods: "mod 3 15.10.82" (TR3/speaker), "IN VERSION: change X2...", a gating mod using a 74LS00 with A14, A15, /IORQ "(5C102 ONLY) mod 1" and "P33 IC1 (IORQ) mod 2" (the 5C102 'dead cockroach' fix), edge connector pinout (underside / component side).

### 069: 6 - TIMEX Spectrum 6A Circuit Diagram 250984.pdf

- **Catalogue:** SPEC-TMX-SCH-069; dated 1984-09-25; Schematic; Timex Dundee; chip Spectrum Issue 6A.
- **Catalogue description:** Hand drawn schematic of ZX Spectrum Issue 6A - TIMEX border on drawing, "initial release"
- **Pages:** 1. **Tier:** A.
- **Contents:** Timex Dundee drawing 356-280106-01 "ZX SPECTRUM CIRCUIT DIAG. ISSUE 6A", part name "FERRANTI VERSION", 25.9.84, initial release, DOMESTIC VERSION (blueprint): Issue 6A board: IC1 ULA 6C001E-7, IC2 Z80A, IC5 ROM, IC27 ZX8401 (address mux/32K DRAM timing replacing the TTL), IC28 74LS04 (optional delay inverters, with LK links), IC6-IC13 lower 16K 4116, IC15-IC22 upper 32K RAM, 470R isolation resistors on the ULA data bus and address lines, LM1889 (IC14) colour modulator with alternative modulator option (LM1889/UM1286), TR6 ZTX313, speaker/MIC/EAR circuit, KB1/KB2 keyboard connectors with the full key matrix diagram, edge connector pinout, optional reset switch, EMI filter, regulators.

### 070: 7 - ULA BLock Level Sketch 061181.pdf

- **Catalogue:** SPEC-???-SCH-070; dated 1981-11-06; Schematic; Unclear.  Initially assume Ferranti but it is marked "SRL81C-1", is SRL Sinclair Research Ltd?.  Could be early Sinclair requirement ideas for ULA logic.
- **Catalogue description:** Early hand drawn logic block sketches of ULA logic
- **Pages:** 1. **Tier:** A.
- **Contents:** Hand-drawn (pen and pencil, annotated) block-level design sketch of the Spectrum ULA, drawing ref "SRL81C-1 6-11-81" - KEY DOCUMENT (the earliest description of the 5C/6C architecture with frequencies): 14 MHz crystal oscillator -> /2 -> A (7 MHz) -> 4-stage synchronous /16 (B, C, D (3.5 MHz?), E, 437.5 kHz) -> 2-stage synchronous /4 (F, G: 109.375 kHz) -> 12-stage synchronous: /7 (H, I, J: count 0->6, 15.625 kHz line rate) -> /8 (K, L, M: 1953 Hz) -> /39 (N, O, P, Q, R, S: count 0->38, 50.08 Hz field rate) -> /32 (flash, ~1.565 Hz); "Hi = reset all counters" via /IORQ /MREQ /RD /WR combination "for test". So 448 pixel clocks (224 CPU T-states) per line and 8x39 = 312 lines per field. DRAM address: two seven-channel 2-line-to-1-line data selectors (row address: D,F,G,H,I,N,O / C?..., column address: P,K,Q,L,R,M,+Vs...) feeding A0-A6 (Hi = tristate, ADSEL Hi = select B), tristated by VIDACC. Data side: KB0-KB4 -> D0'-D4' tristate buffers (/KBD), an 8-bit synchronous parallel-load shift register (dot pattern, SLOAD, serial out), 8-bit data latch (dot pattern, DLATCH), 8-bit data latch (character attributes, ALATCH), 3-bit border colour data latch (D0-D2 on OUT), 3-channel 2-line-to-1 data selector "special" for BLUE/RED/GREEN with BRIGHT (HL) and FLASH (FL) via an EX-OR with the dot data ("data select Hi = select A"), 2-bit data latch for MIC (D3) and EAR/speaker (D4) "incl buffer", D6 = EAR input (D5?, D7 not connected). Memory control: RASEXT (active hi) from /MREQ, A15, A14 ("hi speed inputs 6 ns max"), /RAS output via R/2 gates, tristate control (tristate during refresh portion of /MREQ, "I reg must not be 40-7F"?), CASEXT, CASINT1, CASINT2 -> /CAS, RASINT -> ADSEL, delays "61 ns exactly", "20 ns", "23 ns exactly", "15 ns exactly"; DRAMWE from /WR; /ROMCS from A14, A15 (/MREQ not needed: "this allows ROM CS to go low with M1, permitting use of 350 ns ROMs"); INHIBIT phi STOP from D (and B, C?), SLOAD, ALATCH, BLATCH, DLATCH strobes from B, C, D; /KBD from /IORQ, A0, /RD; BLATCH (border latch) from /IORQ, A0, /WR. Clock: phiCPU output with "phi CPU (v. fast rise edge)", MREQ/IORQ data latch "dual D-type flip flop" capturing MREQ', IORQ' (the contention sampling). Video timing decodes: SYNC from G, F (equivalence), H, I, J (4.6? us), FIELD from N-S, VIDEN from R, Q, S, J..., BLANK from J, I, H, G, BURST from F, G, H, I; INT from H, I, J, K, L, M and FIELD ("INT 9.14 us"?); colour output stage x3 (RED/BLUE/GREEN with BLANK, BURST, K). Circled numbers are gate counts per block. Bit legend at the bottom: attribute byte "BIT 7 6 5 4 3 2 1 0 = F B PAPER INK". Needs a full-resolution read for exact decode terms.

### 071: 10 - Spectrum Issue 2 Schematic 160882.pdf

- **Catalogue:** SPEC-SIN-SCH-071; dated 1982-08-16; Schematic; Sinclair; chip Spectrum Issue 2.
- **Catalogue description:** Sinclair ZX Spectrum issue two schematic with signature
- **Pages:** 1. **Tier:** A.
- **Contents:** Sinclair "ZX Spectrum Circuit Diagram - Issue Two", SRC 102, (c) 16 August 1982, Sinclair Research Ltd: the published-style Issue 2 schematic: IC1 ULA, IC2 CPU, IC3/IC4 74LS157, IC5 ROM, IC6-IC13 4116 150 ns, IC14 LM1889, optional 32K RAM section (IC15-IC22 4532 200 ns, IC25/IC26 74LS157, IC23 74LS00, IC24 74LS00/74LS32 with the RAM type select links), keyboard, speaker/MIC/EAR, power supply, edge connector.

### 072: 11 - 32K Memory Board Drawings and Notes.pdf

- **Catalogue:** SPEC-FER-DRW-072; dated UNDATED; Drawing/Schematic; Sinclair.
- **Catalogue description:** Engineering drawings, hand drawn schematics, notes and photos (scans of the device) of the ZX Spectrum issue 1 32K Memory Daughterboard expansion
- **Pages:** 12. **Tier:** B.
- **Contents:** "32K MEMORY BOARD" (12 pages): Ferranti Ltd, Wythenshawe sketch sheets: full-size PCB artwork (top view, bottom view, red-pen copies) of a Spectrum 32K memory upgrade board; a connection table "ZX SPECTRUM - MEMORY BOARD CONNECTIONS" (LH set / RH set pins); photographs of the assembled board (8x TMS4532-20NL4? RAMs, 74LS157s, 74LS00, 74LS32, 220R, 47 pF); pen schematics of the board (address multiplexers, RAM array, RAS/CAS gating, "ZX SPECTRUM 32K MEMORY").

### 073: 12 - ULA Video Cycle Timing Diagram.pdf

- **Catalogue:** SPEC-FER-SCH-073; dated 1981-11-10; Timing Diagram; Ferranti; chip Early ULA Sketches!.
- **Catalogue description:** Early timing diagram of ULA video cycle with pencil annotations
- **Pages:** 1. **Tier:** A.
- **Contents:** Hand-drawn timing diagram "VIDEO CYCLE", ref "ZX81C-2 10-11-81" (pencil, green and red annotations) - KEY DOCUMENT: A (7 MHz), B (3.5 MHz), C, D, E counter waveforms; /RAS (min 200 low, min 80 precharge, min 25 from E), /CAS (two pulses per /RAS: min 150, min 65 precharge, min 100), RASINT, DLATCH, ALATCH, ADDRESS (row address, column address 1, column address 2, min 20 set-up/hold); numbered timing arcs 1-13; "typically 75 pF loading on RAS, CAS", "typically 35 pF loading on address lines"; "CPU MEMORY CYCLE": /MREQ -> /RAS (arc 13), /CAS (arc 15) "max = 194 - (TH - TL)", 35 ns min; "CPU CLOCK SKEWING": B vs phiCPU: phiCPU is a skewed copy of B with TH > TL (high time longer than low time), TH max = 94 - (13) + (1) + (2), (TH-TL) max = 21 ns, TL min; typ skew ~10 ns ... 21-27 ns. Shows the 5C ULA's video fetch cycle (one row + two column addresses = bitmap byte then attribute byte in page mode) and that the CPU clock is derived from B with a deliberate duty-cycle skew.

### 074: 13 - TIMEX Spectrum Issue 3 Schematic 100683.pdf

- **Catalogue:** SPEC-TMX-SCH-074; dated 1983-06-10; Schematic; Timex Dundee; chip Spectrum Issue 3.
- **Catalogue description:** Timex border, ZX Spectrum Issue 3 schematic (circuit diagram), drawing issue 2
- **Pages:** 1. **Tier:** A.
- **Contents:** Timex Dundee drawing 356-201891-02 "ZX SPECTRUM CIRCUIT DIAG. ISSUE 3", RESTRICTED INFORMATION, dated May 83, changes 01 (2 June 83 initial release), 02 (transistor TR7 added): Issue 3 board blueprint: IC1 ULA (5C112E-2/6C001E-3?), IC2 Z80A, IC3/IC4 74LS157, IC5 ROM (23128...), IC6-IC13 4116, IC15-IC22 upper 32K, IC25/IC26 74LS157, IC23/IC24 74LS00/74LS32 (quad gates), expansion RAM select links (bottom view), LM1889 IC14, UM1233 modulator, regulator, speaker/MIC/EAR, keyboard matrix, edge connector.

### 075: 14 - Dead Cockroach Mod Sketch.pdf

- **Catalogue:** SPEC-FER-SCH-075; dated UNDATED; Logic Diagram; Ferranti Presumably; chip Dead Spider Mod.
- **Catalogue description:** Torn off piece of paper with a sketch of the logic diagram for the ZX Spectrum 5C102 ULA Patch Board
- **Pages:** 1. **Tier:** B.
- **Contents:** Torn note (squared paper) "LS00": the 'dead cockroach' patch for the 5C102: A14 o/s (pin 4) -> LS00 inverter -> NAND with /IORQ (pin 20) -> A14 i/s (ULA pin 36); A15 o/s (pin 5) NAND /IORQ -> inverter -> A15 i/s (ULA pin 37); +5V pin 11, 0V pin 24. Logic: outside I/O cycles the ULA sees A14/A15 unchanged; while /IORQ is low it sees A14 = 1, A15 = 0. (The 5C102 needed its A14/A15 inputs forced during I/O cycles.)

### 076: 15 - Ferranti ULA 6C001 Logic Blocks 3 100383.pdf

- **Catalogue:** SPEC-FER-SCH-076; dated 1983-03-10; Logic Diagram; Ferranti; chip 6C001 (Spectrum).
- **Catalogue description:** Logic block diagram of 6C001 ULA in Ferranti border, large format
- **Pages:** 1. **Tier:** A.
- **Contents:** Ferranti CAD drawing ULA 6C001, Dwg ULA 6C001/3, issues 1 22-9-82, 2 28/10/82, 3 10.3.83: the analogue-cell sheet (Y/U/V DACs, crystal oscillator, TAPE/LS/EAR/MIC cell) - an earlier issue of 016 (not a logic-block diagram as the sheet says); pencil notes on the oscillator resistors (2K / 1K5) and calculations ("1.2 x 07...", "30 x 17.8", "30:1").

### 077: 16a - ULA Timing Diagrams.pdf

- **Catalogue:** SPEC-FER-NOT-077; dated UNDATED; Timing Diagram; Ferranti Presumably.
- **Catalogue description:** Scan of a timing diagram for some ULA signals
- **Pages:** 1. **Tier:** A.
- **Contents:** Hand-drawn on graph paper, circled "1", 5C102 ULA timing diagram 1 (Jan 1982) - KEY DOCUMENT: pixel-level waveforms A?/B, C, D, E (top trace = 7 MHz?), /VIDACC, ADEN, ADSEL, /ADSEL, /RAS, /CAS, DLATCHCK, ALATCHCK, LOAD, BLATCHCK? across one 16-pixel fetch group, annotated "Row Address", "Column 1", "Column 2", "Column 1", "Col 2" (two bitmap/attribute pairs per 16 pixels), pixel numbers 16..42 along the bottom with "(16)" circled, and calculations ("376 - 224 = 152", "76 / 16 ... 124", "2184", binary counter states "1116144 / 1110000 / 111000011"). Gives the exact phase of the fetches and the shift-register LOAD relative to the counter bits.

### 078: 16b - ULA Timing Diagrams.pdf

- **Catalogue:** SPEC-FER-NOT-078; dated UNDATED; Timing Diagram; Ferranti Presumably.
- **Catalogue description:** Scan of a timing diagram for some ULA signals (2)
- **Pages:** 1. **Tier:** A.
- **Contents:** Hand-drawn "2" 5C102 timing diagram 2 (5/1/82?): B, C, D, E, F, G, J, /VIDEN, /VIDACC, /RAS, /CAS, EN', LOAD, LATCHCK over a longer span: shows the start of the display line: VIDEN goes active, then VIDACC windows with RAS/CAS bursts (two RAS each with two CAS per 8 T-states?) repeating every 16 pixels, LOAD pulses each 8 pixels, LATCHCK. Pencil numbers on the left margin (1790, 1793...).

### 079: 16c - ULA Timing Diagrams.pdf

- **Catalogue:** SPEC-FER-NOT-079; dated 1982-01-04; Timing Diagram; Ferranti Presumably.
- **Catalogue description:** Scan of a timing diagram for some ULA signals (3)
- **Pages:** 1. **Tier:** A.
- **Contents:** Hand-drawn "5C102 Timing Diagram 3. 4/1/82": horizontal line timing: E, F, G, H, I, J, K, /VIDEN?, VIDEN', /VIDACC?, LOAD (bursts of 5 pulses), SYNC, BLANK, BURST across a whole line; annotations "228+380 = 672?" (pixel counts), "E=1 F=1 G=0 H=1 I=0 J=1 K=0" at the sync start, "2560 + 64 = 2624". Gives horizontal sync, blanking and colour burst positions in pixel-counter states.

### 080: 16d - ULA Timing Diagrams.pdf

- **Catalogue:** SPEC-FER-NOT-080; dated 1982-01-05; Timing Diagram; Ferranti Presumably.
- **Catalogue description:** Scan of a timing diagram for some ULA signals (4)
- **Pages:** 1. **Tier:** A.
- **Contents:** Hand-drawn "5C102 TIMING DIAGRAM 4 5/1/82" - KEY DOCUMENT: vertical timing: two rows of numbers: line-counter state (310, 311, 0, 1, ... 190, 191, 192, 193, ... 246, 247, 248, 249, 250, 251, 252, 253) and "Line No" (58, 59, 60, 61, ... 250, 251, 252, 253, ... 306, 307, 308, 309, 310, 311, 0, 1) - i.e. counter = TV line - 60 mod 312; waveforms K, L, M, N, O, P, Q, R, S, VIDEN (active for counter lines 0-191), LINE (one pulse per line), FIELD (high from counter 248 to 252 = TV lines 308-311 i.e. 4 lines of field sync), /SYNC (line syncs, broad pulses during FIELD), BLANK, and at counter 248: J, I, H expanded and "/INT <- 9.14 uSecs": the interrupt is a single 9.14 us pulse (= 32 CPU T-states at 3.5 MHz) at the start of counter line 248, i.e. 64 lines before display line 0. 312 lines per field.

### 081: 16e - ULA Timing Diagrams.pdf

- **Catalogue:** SPEC-FER-NOT-081; dated UNDATED; Timing Diagram; Ferranti Presumably.
- **Catalogue description:** Scans of a timing diagram for some ULA signals (5)
- **Pages:** 5. **Tier:** A.
- **Contents:** Five pages of hand-drawn counter waveforms on graph paper (circled 1-6), the full ULA divider chain plotted stage by stage with cumulative counts above: (1) OSC, A, B, C, D, E with oscillator cycle numbers 1-26; (2) B-H with counts 26..130; (3) E-K with counts 128..960 (32 per step); (4) H-M with counts 1024..4352; (5) K-P (with "G=1"?), counts to 50176, "229376 <-> 50176 <-> 279552"; (6) N-S with counts, "1732 <- 392 -> 2124"?; p5 also "34944 <- 34944 -> 69888". 69888 = 312 x 224 = T-states per 48K frame; 34944 = half. Documents the exact divide ratios (/7 for H-J, /8 K-M, /39 N-S?) and where each stage toggles.

### 082: 17 - Spectrum Hardware Folder.pdf

- **Catalogue:** SPEC-FER-FOL-082; dated UNDATED; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** Physical folder that contained docs 065 - 082
- **Pages:** 1. **Tier:** D.
- **Contents:** Photo of the pink folder "SPECTRUM HARDWARE" (held 065-082). No content.

## ULA 7K010 drawings (folder 087)

### 083: 1 - ULA 7K010 BLocks 2  200685.pdf

- **Catalogue:** SPEC128-FER-SCH-083; dated 1985-06-20; Logic Diagram; Ferranti; chip 7K010 (Spectrum 128K).
- **Catalogue description:** Ferranti logic diagram (logic blocks) of 7K010 ULA
- **Pages:** 1. **Tier:** A.
- **Contents:** Ferranti CAD drawing ULA-7K010, Dwg LD6790/ULA7K010/2, issues 1 11-6-85, 2 20-6-85 (margin "7K010/2"): the 7K010 cell-macro sheet: toggle flip-flop, toggle with synchronous reset, D latch with clear "DC", D with enable and synchronous reset, latch with set, and an equivalence gate "F = G" (EX-NOR from NOR gates). Same style as 014 for the 6C001.

### 084: 2 - ULA 7K010 Top Level Diagram 160586.pdf

- **Catalogue:** SPEC128-FER-SCH-084; dated 1986-05-16; Logic Diagram; Ferranti; chip 7K010 (Spectrum 128K).
- **Catalogue description:** Ferranti logic diagram (top level) of 7K010 ULA
- **Pages:** 1. **Tier:** A.
- **Contents:** Ferranti CAD logic diagram "ULA 7K010 TOP LEVEL DIAGRAM" (Spectrum 128 ULA), 1986-05-16 per sheet (issue 3?), faded blueprint on several sheets taped together: the later issue of 022: gate-level 7K010 (MUX1/MUX2, latches, counters, video outputs RED/GREEN/BLUE/BRIGHT/CSYNC, A0-A7 address outputs, /INT, /CPU clock...). Hard to read; 022 is the cleaner copy.

### 085: 3 - ULA 7K010 Blocks 5.pdf

- **Catalogue:** SPEC128-FER-SCH-085; dated 1985-06-20; Logic Diagram; Ferranti; chip 7K010 (Spectrum 128K).
- **Catalogue description:** Ferranti logic diagram logic blocks) of 7K010 ULA
- **Pages:** 1. **Tier:** A.
- **Contents:** Ferranti CAD drawing ULA 7K010, Dwg 7K010/5, issue 1 20-6-85: the 7K010's /MIC/LS output cell (two transistors driven by /LS and MIC into one pin through 3K1/4K1/520R/1K network: the three-level speaker/MIC output) and the EAR input cell (4K1 + 280R into a Schmitt-like differential pair with 4K1/3K6/2K1 feedback giving hysteresis, output EAR(CML) via 180R emitter follower). The 128K's EAR input has hysteresis; MIC and speaker share one pin with three levels.

### 086: 4 - ULA 7K010 DC AC Specification 090486.pdf

- **Catalogue:** SPEC128-FER-DAT-086; dated 1986-04-09; Datasheet; Ferranti.
- **Catalogue description:** Ferranti ULA 7K010 Datasheet - DC and AC specifications
- **Pages:** 5. **Tier:** A.
- **Contents:** Ferranti "ULA 7K010 DC AND AC SPECIFICATION" (5 pages, issues 24/6/85, 26/9/85, 17/10/85, 9/4/86): same content as 028 without pencil notes (pin requirements by cell type, DC characteristics, AC clock spec at 17.7345 MHz with Tp = 56.39 ns, T1/T2 >= 0.46 Tp, pinning arrangement).

### 087: 5 - 7K010 Drawings Folder.pdf

- **Catalogue:** SPEC128-FER-FOL-087; dated UNDATED; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** Physical folder that contained docs 083 - 087
- **Pages:** 1. **Tier:** D.
- **Contents:** Photo of the pale blue folder "7K010 DRAWINGS" (held 083-087). No content.

## Spectrum ULA drawings: 5C102 and 6C001 specifications, test programs (folder 098)

### 088: 1 - Plastic Wallet containing Documents.pdf

- **Catalogue:** SPEC-FER-FOL-088; dated UNDATED; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** Plastic wallet containing some documents, ink has imprinted the following document's top page onto this plastic doc
- **Pages:** 1. **Tier:** B.
- **Contents:** Photo of a plastic wallet with a document showing through, mirror-printed ink transfer: Ferranti "5C000 CML 440 CELL ARRAY", "ULA 5C102 Specification": title VIDEO DISPLAY GENERATOR, 40-pin plastic DIL, 0 to +50 C, 4.75-5.25 V; inputs KB1-KB4, /MREQ, /WR, /RD, /IORQ, A14, A15, D5, D7, OSC; outputs /INT, /RAS, /CAS, /DRAMWE, phiCPU, /ROMCS, U, V, Y, A1-A6; input/outputs KB0, A0, TAPE/LS, D0-D4, D6; supplies GND 0V, VCC1 5V +-5%, VCC2 2V nominal; issues 1 (?.?.81) and 2 (?.2.82). (On the 5C102, D5 and D7 are inputs only and D6 is the EAR read bit; KB0 and A0 double as I/O - test/multiplexed pins.)

### 089: 2 - ULA 5C102 Specification and Additional Notes 040282.pdf

- **Catalogue:** SPEC-FER-DAT-089; dated 1982-02-04; Datasheet/Notes; Ferranti.
- **Catalogue description:** ULA 5C102 Specification and additional test notes
- **Pages:** 17. **Tier:** A.
- **Contents:** "ULA 5C102 Specification and Additional Notes" (17 pages, 4/2/82): p1 the typed 5C000 CML 440-cell-array / ULA 5C102 specification cover (as 088); p2 DC characteristics over the operating temperature range (ICC1 60 mA, ICC2 120 mA; VIL/VIH/IIL/IIH for KB0-KB4, TAPE/LS and other inputs; VOL/VOH for /RAS /CAS /DRAMWE /ROMCS A0-A6, /INT D0-D4 D6, phiCPU; IOFF tristate leakage /RAS A0-A6); p3 5C102 pinout (40 pins: 1 /CAS, 2 /WR, 3 /RD, 4 /DRAMWE, 5-11 A0-A6, 12 /INT, 13 VCC2, 14 VCC1, 15 U, 16 V, 17 Y, 18 D0, 19 KB0, 20 KB1, 21 D1, 22 D2, 23 KB2, 24 KB3, 25 D3, 26 KB4, 27 D4, 28 TAPE/LS, 29 D5, 30 D6, 31 D7, 32 phiCPU, 33 /IORQ, 34 /ROMCS, 35 /RAS, 36 A14, 37 A15, 38 /MREQ, 39 OSC, 40 GND); p4 "ULA5C102" pin-by-pin I/O cell types (F33 totem pole O/P, F1 5K emitter follower I/P + 16K pull-up, F36 tristate + F1, F34 tristate O/P, F43 open collector O/P + 5K pull-up, analogue O/P U/V/Y, 3VBE emitter follower I/P (KB0-KB4) + 16K pull-up + O/C O/P, 3-level O/P + 1 VBE inverter I/P (pin 28 TAPE/LS), F44 XTAL OSC I/P); p5 "FOR PROBE TEST" pin list (which pins are I/O, tristate, which need special loads; *13 VCC2 18R between pins 13 and 14; 15-17 U/V/Y to window detectors...); p6 crystal oscillator buffer and tristate tester circuits; p7 Y output circuit with TRUTH TABLE OF OUTPUT VOLTAGES (inverted luma; REF black /HL x R0 G0 B0 /SYNC 1 = 2.40 V; HL=1: red 2.10, green 1.79, blue 2.25; HL=0 (bright) white 1.00; sync ~4.1 V) and resistor weights (R 4K, G 2K, B 8K, /HL 5K/2K, /SYNC 4K); p8 Y probe-test comparators (sync+black, HL white); p9 U output circuit and table (B', /G', /R', /BURST: ref 2.96, B'=1 ... 1.00, R' 1.98?, G 2.30, 2.63, burst 1.89); p10 U probe test; p11 V output circuit and table (R*, /G*, /B*, BURST*, /BURST*: ref 3.27, 1.87, 2.10, 3.03, 2.33...); p12 V probe test; p13 TAPE/LS circuit (MIC and /LS transistors driving the shared pin through 400R/1K/8K/5K; EAR comparator with 2K/4.4K (was 3.4K on Mk1)/5K/16K/1.7K hysteresis network) with output table /LS 0 MIC 0 -> 4.0 V; /LS 1 MIC 0 -> 0.74 V; /LS 1 MIC 1 -> 0.24 V; p14 "PACKAGE TEST" TAPE/LS test (comparators to Membrain, high for /LS=0 MIC=0 / /LS=1 MIC=1; EAR signal input from Membrain); p15 sample-and-hold reference with ZN429 DAC and comparators for analogue output testing; p16 5C102 package test channel allocation (channels 41-68: D->A address, take sample, Y/U/V comparator levels, Tape LS/MIC/EAR, clock buffer, tristate test); p17 data sheets MC14066B quad analogue switch, ZN424P op-amp, ZN429 8-bit DAC.

### 090: 3 - Membrain Prog 5C114 031282.pdf

- **Catalogue:** SPEC-FER-COD-090; dated 1982-12-03; Program/Code Listing; Ferranti.
- **Catalogue description:** Code listing for "Membrain" test program
- **Pages:** 5. **Tier:** B.
- **Contents:** Printout "MEMBRAIN PROG 5C114" (5 pages): "5C114 MK2 PACKAGE TEST ISSUE 3A, 3-12-82" for the Membrain tester (Vcc/GND pins, parallel buffer board, current limit 400 mA): a test-vector program in Membrain syntax (T(n) steps with pin lists H/L/X, C(n) clock counts, R(n) repeats, GP(23) groups...) for the 5C114 (NTSC Spectrum ULA). Mostly uncommented; a pencil arrow "run to here".

### 091: 4 - 6C001 Membrain Prog - 6C001 Part Probe 150483.pdf

- **Catalogue:** SPEC-FER-COD-091; dated 1983-04-15; Program/Code Listing; Ferranti.
- **Catalogue description:** Code listing for "Membrain" test program (2)
- **Pages:** 8. **Tier:** A.
- **Contents:** Printout "6C001 PART PROBE 15 APRIL 1983" Membrain program (8 pages): 6C001 probe (wafer) test with comment lines naming each section: COUNTER TEST (C(30000) clocks, COUNT=229376), TEST KEYBOARD, TEST CPU RD & WR, TEST CPU HALTING (the phiCPU stop/contention), TEST INT, READ ROW ADD (n) / READ COL 1 ADD 1ST / READ COL 2 ADD 2ND (the video DRAM addresses for rows 0-14+), ADD BUS IS TRISTATE COUNT=..., TEST SYNC, TEST DOT PATTERN & SHIFT REG, TEST BORDER, HL WHITE, TEST TAPE-LS, TEST EAR, Y/U/V LEVELS, TEST BLANK, TEST FLASH ("COUNT=..." cycle counts give where each event falls). A functional test-vector description of the 6C001 - potentially a ground-truth source for exact cycle positions (needs careful decoding of the Membrain syntax).

### 092: 5 - 6C001 Membrain Prog - 6C001 Package Test 270683.pdf

- **Catalogue:** SPEC-FER-COD-092; dated 1983-06-27; Program/Code Listing; Ferranti.
- **Catalogue description:** Code listing for "Membrain" test program (3)
- **Pages:** 8. **Tier:** A.
- **Contents:** Printout "6C001 PACKAGE TEST 27 JUNE 1983 MEMBRAIN" (8 pages): "ULA 6C001 SHM TEST PROGRAM (PACKAGES ONLY) ISSUE 2 27-06-83": same structure as 091 for packaged parts (VCC pins 14, VCC2 13, GND 40, disconnect pins 13,15,16,17,28,39; connect buffer card in parallel), with sections TEST KEYBOARD, TEST INT, TEST CPU RD & WR, TEST CPU HALTING, READ ROW ADD n / COL 1 / COL 2, ADD BUS IS TRISTATE COUNT=, TEST SYNC, TEST DOT PATTERN & SHIFT REG, TEST BORDER, TEST EAR-TAPE-LS, TEST BLANK, SAMPLE & TEST BLACK, Y LEVELS, WHITE, BLUE, RED, GREEN..., HL WHITE, TEST FLASH.

### 093: 6 - ULA 5C102 Specification 040282.pdf

- **Catalogue:** SPEC-FER-DAT-093; dated 1982-02-04; Datasheet; Ferranti.
- **Catalogue description:** ULA 5C102 Specification (doc 089 contains a scan of this)
- **Pages:** 3. **Tier:** A.
- **Contents:** Typed "ULA 5C102 Specification" (3 pages; issues 14-12-81 and 14-2-82): the original of the pages scanned in 089 p1-p3: cover (pinning requirements), DC characteristics, and the 40-pin pinout drawing (Ferranti Electronics Limited, Gem Mill, Chadderton).

### 094: 7 - ULA5C102 Testprogram.pdf

- **Catalogue:** SPEC-FER-NOT-094; dated UNDATED; Notes; Ferranti.
- **Catalogue description:** Hand drawn/written description of ULA 5C102 Test Program
- **Pages:** 8. **Tier:** A.
- **Contents:** Handwritten "ULA5C102 Test program" description (8 numbered pages) - KEY DOCUMENT (an engineer's functional description of the ULA). p1: keyboard read: /IORQ, /RD, A0 low, clock until phiCPU completes a whole cycle, read D0-D4 = KB inputs; removing any condition tristates the data pins. Counter: with A14=A15=1 the counter runs in two blocks, A-G clocked by the main clock, H-S can be clocked separately by a test combination (/IORQ=/MREQ=/RD low, /WR high); during the active part of the field the counter state appears on the address pins in three successive stages: ROW, COLUMN1, COLUMN2 addresses (7 bits each), which together specify F-S. Sequence: address bus tristate -> active (row address) -> /RAS and /CAS low together, pins read COLUMN1 -> /CAS high then low again -> COLUMN2. p2: counter strategy; "The counter counts 312 lines per frame (field), only lines 0 to 191 are active. Also, only the first 4/7ths of each active line is active" (4/7 x 224 = 128 T-states); stages A-E tested via /ADEN (internal: whether the address pins are tristate inputs or outputs), /RAS, /CAS: simple decodes of A-E (timing diagram 1); line and frame sync are simple decodes of the counter, seen on the Y output. Margin: the state of S may be read on KB0 by setting /MREQ=/IORQ=/WR low, /RD high. p3: dot pattern and shift register: after line sync wait for /RAS; DLATCH data byte then ALATCH data byte (diagram); "bit 7 is clocked out first"; attribute 00000111 = background black, foreground white; highlight: 01000111 gives highlighted white; flash: 10000111 - clock S 32 times to change state of T (the flash flip-flop toggles every 32 frames, i.e. a 64-frame flash cycle) and Y gives the opposite colour; clock S another 32 times, changes again. p4: foreground/background: DLATCH 11111000 gives 5 dots foreground then 3 background; ALATCH 00XXXYYY: XXX paper (background), YYY ink (foreground); border: data on D0-D2, /IORQ low, A0 low, /WR low, clock until phiCPU completes a whole cycle; border appears during the non-active portion of each line and top and bottom; MIC/LS register loaded the same way: D4 -> /LS, D3 -> /MIC: bit4 lo bit3 hi -> TAPE/LS pin 0.65-0.85 V; bit4 lo bit3 lo -> < 0.3 V; bit4 hi bit3 hi -> > 3.7 V. p5: EAR input: load MIC/LS with bit 4 lo, bit 3 hi; read like the keyboard: /IORQ /RD A0 low, clock a whole phiCPU cycle, EAR data on D6; 1 V on TAPE/LS pin -> D6 hi; 0.5 V -> D6 lo ("these may be reversed depending on layout of the peripheral cells"); blanking and sync: clock through a whole TV line checking blanking (black level) and sync occur at the right time; INT and field sync occur at the proper point in the video field. p6: U and V outputs: check burst pulses (width and voltage); positive in even lines (K=0)... the V burst should be -ve (PAL alternation by line counter bit K); colour levels: U black 2.011, delta blue -0.963, red +0.321, green +0.642, burst 0.876; V black 1.928, blue -0.227, red +1.364, green -1.136, burst +0.909; for odd lines (K=1) multiply the V deltas by -1; colour table (B,R,G bits for black, blue, red, magenta, green, cyan, yellow, white). p7: CPU memory: A14=A15=/MREQ=0 -> /RAS tristate (ROM area: the ULA leaves /RAS floating); A14=A15=0 -> /ROMCS low (no /MREQ term); A15=/MREQ=/RD=0, A14=1, /WR=1 -> /RAS and /CAS both low, /DRAMWE high; A15=/MREQ=/WR=0, A14=/RD=1 -> /RAS, /CAS, /DRAMWE all low. phiCPU test: in the non-active portion phiCPU clocks at 1/4 of the main clock (14 MHz/4 = 3.5 MHz); start and end of blanking, line sync and burst occur with the +ve going edge of phiCPU. p8: "Testing phiCPU halting": clock H-S into the active part of the field; hold /MREQ, /IORQ, A14 high and A15 low; clock A-G: phiCPU only clocks when D and E are both lo, otherwise phiCPU is held lo (use /RAS and /CAS to work out where D and E are); if A14 lo or A15 hi, phiCPU clocks regardless of D and E. Then hold /MREQ=/IORQ=A14=A15=hi: clock until phiCPU goes low, take /IORQ low, clock forward and check phiCPU remains lo and is only released when D and E are both lo; try all combinations of C, D, E. (=> the CPU clock is stopped, held LOW, whenever a contended address 0x4000-0x7FFF is on the bus with /MREQ high, or /IORQ is low, and D or E is high; it runs only when D=E=0: 2 of every 8 T-states in the active area. This is the 6,5,4,3,2,1,0,0 pattern. On the 5C102 /IORQ low alone stops the clock, independent of A14/A15 - A0 not specified in the test.)

### 095: 8 - TIMEX ULA IC Drawing 171182.pdf

- **Catalogue:** SPEC-TMX-DRW-095; dated 1982-11-17; Drawing; Timex.
- **Catalogue description:** Timex bordered drawing of ULA Chip
- **Pages:** 1. **Tier:** B.
- **Contents:** Timex Corporation (Solid State Products) drawing 330-810851 "IC PACKAGE, ULA" rev A-C (6-2-82, 17 Aug 1982 stamp, "add spec ref note"): 40-pin DIL package dimensions; approved vendor Ferranti part no. 2C158 (alternate 2C184E); reference spec EG-M-507. (ZX81/TS1000 ULA.)

### 096: 9 - TIMEX ULA TS-1000 Engineering Specification 221182.pdf

- **Catalogue:** TS1000-TMX-SPC-096; dated 1982-11-22; Specification; Timex.
- **Catalogue description:** Timex Product Engineering Specification for TS-1000 "Logic Array" (ULA Chip)
- **Pages:** 7. **Tier:** B.
- **Contents:** Timex "PRODUCT ENGINEERING SPECIFICATION, ELECTRONIC PRODUCT DEVELOPMENT" EG-M-507 rev B (9/20/82 new, 11/22/82 rewrite) "LOGIC ARRAY, TS-1000" (7 sheets) with Ferranti pen annotations: scope (logic array I/O controller for TS1000 model M330), description (keyboard buffer, 8-bit shift register for tri-level TV/TAPE output, countdown chain for line sync ("frame sync is produced by uP & software not ULA"), ROM and RAM chip select, ceramic oscillator ("only one pin")); functional description (TTL compatible inputs with 16K pull-up "on all TTL except A8, A?", tristate outputs A0-A8, open-collector outputs D0-D7, higher-threshold inputs KB0-KB4 USA/UK, ceramic oscillator input, tri-level output TV/TAPE; "there is no hysteresis on our I/P"), ceramic oscillator circuit (6.5 MHz); pin definitions (D0-D7, KB0-KB4, A0-A8 character address outputs/tristate, USA/UK read with KB data to determine TV system 50/60 Hz, TAPE IN, /MREQ, /IORQ, /M1, /WR, /RD, /HALT, phi clock to CPU, /NMI, TV/TAPE composite video and cassette output, /ROMCS, /RAMCS); AC characteristics (ROMCS/RAMCS delay from MREQ, A0-A8 output delay from M1 "56 ns max", data output from IORQ...); DC characteristics (Ferranti note: with sink currents of only 2 mA operation might be too slow; ours are 8 mA; "our tape i/p VIL 0.2 V max, VIH 1.0 V min"); tri-level output white 4.0 V, black 3.0 V, sync 0.1-0.4 V; pin designation (40-pin).

### 097: 10 - ULA 6C001 Specification 260882.pdf

- **Catalogue:** SPEC-FER-DAT-097; dated 1982-08-26; Datasheet; Ferranti.
- **Catalogue description:** ULA 6C001 Specification
- **Pages:** 2. **Tier:** A.
- **Contents:** Typed Ferranti "ULA 6C001 Specification" (2 pages, issue 1 26.8.82): "6C000 CML 528 CELL ARRAY", title VIDEO DISPLAY GENERATOR, 40-pin plastic DIL, 0-50 C, 4.75-5.25 V; pinning as 5C102 (inputs KB1-KB4, /MREQ, /WR, /RD, /IORQ, A14, A15, D5, D7, OSC; outputs /INT, /RAS, /CAS, /DRAMWE, phiCPU, /ROMCS, U, V, Y, A1-A6; I/O KB0, A0, TAPE/LS, D0-D4, D6); DC characteristics (ICC1 40 mA, ICC2 80 mA - lower than the 5C102's 60/120).

### 098: 11 - Spectrum ULA Drawings Folder.pdf

- **Catalogue:** SPEC-FER-FOL-098; dated UNDATED; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** Physical folder that contained docs 089 - 096
- **Pages:** 1. **Tier:** D.
- **Contents:** Photo of the orange folder "SPECTRUM ULA DRAWINGS" (held 088/089-097). No content.

## Kempston DFS for Spectrum (folder 101)

### 099: 1 - Kempston DFS hand drawn schematic.pdf

- **Catalogue:** DFS-???-SCH-099; dated UNDATED; Schematic; UNKNOWN; chip Kempston DFS.
- **Catalogue description:** Hand drawn schematic of "Kempston DFS For Spectrum"
- **Pages:** 1. **Tier:** B.
- **Contents:** Hand-drawn schematic "KEMPSTON DFS FOR SPECTRUM" (disk filing system interface): WD1770 FDC (16 MHz clock from a 74LS04 crystal oscillator, 74LS74 divider?), 2764 8K EPROM and optional 6264 8K RAM, 74LS374 drive/side latch (D0-D4: side select, drive 0-3) with 7416 open-collector drivers, MO/WD/WG/DIRC/STEP outputs, WPT/INDEX/TR00/RDATA inputs, 7805 regulator from 9V. Port decoding written on the sheet: "Select 1770: IORQ with A4 low, A1 & A3 toggled for 1770 A0,1"; "Enable 2764 & optional RAM: reset or IORQ with A1 low & A4 high"; "Disable: IORQ with /W, A3 & A5 low, A1 & A4 high". Paging via a 74LS74 flip-flop driving ROMCS; A13 selects ROM/RAM; M1 gating. (A third-party interface - Kempston Disc Interface - useful if Vitrine ever adds it.)

### 100: 2 - Copy of 1.pdf

- **Catalogue:** DFS-???-SCH-100; dated UNDATED; Schematic; UNKNOWN; chip Kempston DFS.
- **Catalogue description:** Copy of Document 098 - "Hand drawn schematic of "Kempston DFS For Spectrum""
- **Pages:** 1. **Tier:** B.
- **Contents:** Copy of 099 (same Kempston DFS schematic).

### 101: 3 - Kempston DFS for Spectrum Folder.pdf

- **Catalogue:** DFS-FER-FOL-101; dated UNDATED; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** Physical folder that contained docs 098-099
- **Pages:** 1. **Tier:** D.
- **Contents:** Photo of the green Eastlight Slimpick wallet "KEMPSTON DFS FOR SPECTRUM" (held 099-100). No content.

## ZX81 ULA and ZX Printer logic (unnamed folder 107)

### 102: 1 - ULA 2C210 Logic 1 Issue 1 120182.pdf

- **Catalogue:** ZX81-FER-SCH-102; dated 1982-01-12; Logic Diagram; Ferranti; chip 2C210 (ZX81).
- **Catalogue description:** Logic diagram of 2C210 ULA - Top Level. Drawing issue 1.
- **Pages:** 1. **Tier:** B.
- **Contents:** Ferranti CAD logic diagram "ULA-2C210 LOGIC", Dwg LD6679/ULA2C210/1, issue 1 12/01/82 (ZX81/TS1000 ULA, later revision of the 2C184): gate-level: D0-D7 inputs with pull-ups (PN?), 8-bit character shift register with latches, KB0-KB4 + USA/UK? inputs, TAPE IN, ceramic oscillator, line counter chain, 3-level TV/TAPE output, NMI, A0-A8 outputs, /ROMCS /RAMCS ("see cct diagram"), /HALT, /M1, /MREQ, /IORQ inputs.

### 103: 2 - ULA 2C158 Blocks Issue 4 240980.pdf

- **Catalogue:** ZX81-FER-SCH-103; dated 1980-09-24; Logic Diagram; Ferranti; chip 2C158 (ZX81).
- **Catalogue description:** Logic blocks diagram of 2C158 ULA - Drawing issue 4. Drawing ULA 2C158/2
- **Pages:** 1. **Tier:** B.
- **Contents:** Ferranti CAD drawing ULA 2C158, Dwg ULA 2C158/2, issue 4 24-9-80 (margin note "2C210 peripherals"): cell sheet for the ZX81 ULA: data latch, T-type with reset, D-type flip-flop with reset ("replaced in shift register (D-types)"), TAPE IN input cell, ceramic oscillator, pins KB0-KB4, pins D0-D7, TV/TAPE output (3-level), pins ROMCS/RAMCS, pins A0/A1, pins A2-A8, pins MREQ/WR/RD/M1/HALT/IORQ/A14/A15/UK-USA input cells, NMI output, pin phi (CPU clock).

### 104: 3 - ZX81 Pencil Schematic Sketch.pdf

- **Catalogue:** ZX81-FER-NOT-104; dated UNDATED; Schematic/Notes; UNKNOWN.
- **Catalogue description:** Pencil sketches of circuits
- **Pages:** 1. **Tier:** B.
- **Contents:** Pencil sketch "ZX81": TAPE IN input cell (pin 20, diode clamps, 400R, 5K to 0.9V, transistor + 16K, CML output with 2K) and the TV/TAPE 3-level video output (pin 16: VIDEO and SYNC transistors, 2K/4.4K/1K/200R): levels white 4 V, black 2.8 V, sync 0 V.

### 105: 4 - ULA 2C158 Logic 1 issue 5 260980.pdf

- **Catalogue:** ZX81-FER-SCH-105; dated 1980-09-26; Logic Diagram; Ferranti; chip 2C158 (ZX81).
- **Catalogue description:** Top level logic diagram of ULA 2C158.
- **Pages:** 1. **Tier:** B.
- **Contents:** Ferranti CAD logic diagram "ULA-2C158", Dwg LD6532/ULA2C158/1, issues 1-5 (21/8/80 ... 26/9/80): gate-level logic of the 2C158 (the first ZX81 ULA): same structure as 102/011 (data inputs D0-D7 with pull-ups, character shift register and latches, KB0-KB4, TAPE IN, oscillator, line counter, 3-level output, A0-A8, ROM/RAM CS "see cct diagram").

### 106: 5 - ULA1026 Logic 1 Issue 1 310381.pdf

- **Catalogue:** PRN-FER-SCH-106; dated 1981-03-31; Logic Diagram; Ferranti; chip 1026 (Printer).
- **Catalogue description:** Top level logic diagram of ULA 1026 (ZX Printer ULA)
- **Pages:** 1. **Tier:** B.
- **Contents:** Ferranti CAD logic diagram "ULA-1026", Dwg LD6611/ULA1026/1, issue 1 31/3/81 (ZX Printer ULA): small gate-level design: inputs FEED/CLEAR (Schmitt type 2), /RD, /WR, A2, /IORQ, D1, D2, MOTOR SPEED RC, PAPER I/P, PHOTO I/P (encoder, Schmitt type 3); flip-flops; outputs BRAKE O/P, MOTOR O/P, ZAP O/P (stylus), D6, D7 (status to CPU: D6 = printer present?/D0 encoder, D7...). Emulation-relevant for a ZX Printer: the full port logic.

### 107: 6 - Unnamed Folder.pdf

- **Catalogue:** GEN-FER-FOL-107; dated UNDATED; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** Physical folder that contained docs 101-105
- **Pages:** 1. **Tier:** D.
- **Contents:** Photo of a plain buff folder (unnamed; held 102-106). No content.

## Spectrum ULA 5C102/5C112 logic (folder 118)

### 108: 1 - ULA 5C102 Blocks 1 Issue 1 260182.pdf

- **Catalogue:** SPEC-FER-SCH-108; dated 1982-01-26; Logic Diagram; Ferranti; chip 5C102 (Spectrum).
- **Catalogue description:** Logic blocks diagram of 5C102 ULA (1 of 3)
- **Pages:** 1. **Tier:** A.
- **Contents:** Ferranti CAD drawing "ULA-5C102 (NB 1 OF 3)", Dwg LD6701/ULA5C102/2, issue 1 26/1/82: the cell-macro sheet for the 5C102 (toggle FF, toggle with synchronous reset, latch with clear, D with enable and synchronous reset, latch with set, equivalence gate) - same set as 014/083.

### 109: 2 - ULA 5C102 Blocks 2 Issue 3 010782.pdf

- **Catalogue:** SPEC-FER-SCH-109; dated 1982-07-01; Logic Diagram; Ferranti; chip 5C102 (Spectrum).
- **Catalogue description:** Logic blocks diagram of 5C102 ULA (2 of 3)
- **Pages:** 1. **Tier:** A.
- **Contents:** Ferranti CAD drawing "CIRCUIT DIAGRAM ULA-5C102 (2 OF 3)", Dwg ULA5C102/3, issues 1 8.2.82, 2 3.3.82, 3 1.7.82: transistor-level analogue cells of the 5C102: U signal (BLUE*, GREEN*, RED*, BURST* inputs), V signal (RED*, GREEN*, BLUE*, BURST*, BURST*), Y signal (HL, RED, GREEN, BLUE, SYNC), the TAPE/LS cell (EAR/LS/MIC with the 4K4 hysteresis resistor), crystal oscillator F64, output cells F33 (modified) and F34 (tristate) with enable/data.

### 110: 3 - ZX Spectrum Keyboard Pen Sketch.pdf

- **Catalogue:** SPEC-FER-SCH-110; dated UNDATED; Notes/Schematic Sketch; UNKNOWN; chip Spectrum Keyboard.
- **Catalogue description:** A scan of document 067
- **Pages:** 1. **Tier:** B.
- **Contents:** Pen sketch "ZX Spectrum keyboard" - a scan of document 067 (same key matrix drawing).

### 111: 4 - 5C102 Blocks 3 Issue 1 090282.pdf

- **Catalogue:** SPEC-FER-SCH-111; dated 1982-02-09; Logic Diagram; Ferranti; chip 5C102 (Spectrum).
- **Catalogue description:** Logic blocks diagram of 5C102 ULA (3 of 3)
- **Pages:** 1. **Tier:** A.
- **Contents:** Ferranti CAD drawing "CIRCUIT DIAGRAM 5C102 (3 OF 3)", Dwg ULA 5C102/4, issue 1 9-2-82: remaining I/O cells: F36 (emitter follower output with 4K), RTL.2 (2K5 pull-up inverter), EF1 (input emitter follower with 16K pull-up and 4K4/5K/2K CML level shifter), RTL.1 (resistor array R=1K7), OC (open collector), F1 (5K input, 2K CML), F43 (open collector output with 4K/5K).

### 112: 5 - ULA 5C112 Logic 1 Issue 1 300682.pdf

- **Catalogue:** SPEC-FER-SCH-112; dated 1982-06-30; Logic Diagram; Ferranti; chip 5C112 (Spectrum).
- **Catalogue description:** Top level logic diagram of 5C112 ULA
- **Pages:** 1. **Tier:** A.
- **Contents:** Ferranti CAD logic diagram "ULA-5C112 Logic 1", issue 1 30/6/82: gate-level 5C112 (the Issue 2 Spectrum ULA following the 5C102), photographed in sections; pencil additions at the bottom right (a redesign sketch: foreground/background, G->B notes "R/G -> BL"). Same structure as 113/114/020.

### 113: 6  - ULA 5C102 Logic 1 Issue 4 220182.pdf

- **Catalogue:** SPEC-FER-SCH-113; dated 1982-01-22; Logic Diagram; Ferranti; chip 5C102 (Spectrum).
- **Catalogue description:** Top level logic diagram of 5C102 ULA
- **Pages:** 1. **Tier:** A.
- **Contents:** Ferranti CAD logic diagram "ULA-5C102", Dwg LD6701/ULA5C102/1, issues 1 16/12/81, 2 6/1/82, 3 12/1/82, 4 22/1/82 (margin "ULA 5C102"): gate-level 5C102 top level (the first production Spectrum ULA).

### 114: 7 - ULA 5C102 MK3 Logic 1 Issue 6 100382.pdf

- **Catalogue:** SPEC-FER-SCH-114; dated 1982-01-22; Logic Diagram; Ferranti; chip 5C102 (Spectrum).
- **Catalogue description:** Top level logic diagram of 5C102 ULA mk 3
- **Pages:** 1. **Tier:** A.
- **Contents:** Ferranti CAD logic diagram "ULA-5C102 Mk 3", Dwg LD6701/ULA5C102/1, issues to 6 (10/3/82): the Mk3 5C102 top level. 113 vs 114 differences = the 5C102 fixes (compare later).

### 115: 8 - ULA 1050 Logic 1 Issue 1 071183.pdf

- **Catalogue:** ???-FER-SCH-115; dated 1983-11-07; Logic Diagram; Ferranti; chip 1050.0.
- **Catalogue description:** Top level logic diagram of ULA 1050
- **Pages:** 1. **Tier:** B.
- **Contents:** Ferranti "ULA1050 CIRCUIT DIAGRAM", Dwg ULA1050/1, issue 1 7/11/83: a small ULA: ten key inputs K0-K9 (pins P11, P13-P20, P22) through B1 input cells and 30K pull-ups, gated by A11 (P9) and A12 (P7) into five open-collector outputs D0-D4 (pins P10, P12, P21, P1, P2), enabled by /IORQ (P5), /RD (P4) and A0 (P6). Two groups of five inputs selected by A11 or A12 low, read on D0-D4 when /IORQ, /RD, A0 low: exactly the Sinclair ZX Interface 2 joystick ports (keyboard half-rows 1-5 (A11) and 6-0 (A12)). Probably the Interface 2 ULA. Cell circuits B1-B4 with test currents.

### 116: 9 - ULA 1026 Blocks 2 Issue 1 250581.pdf

- **Catalogue:** PRN-FER-SCH-116; dated 1981-05-25; Logic Diagram; Ferranti; chip 1026 (Printer).
- **Catalogue description:** Block level logic diagram of ULA 1026 (ZX Printer ULA)
- **Pages:** 1. **Tier:** B.
- **Contents:** Ferranti CAD drawing ULA 1026, Dwg ULA 1026/2, issue 1 25-5-81 (ZX Printer ULA I/O cells): same content as 010 (photo input Schmitt type 3 with comparator, motor speed RC Schmitt type 1, paper input, D0 output, D7 tristate, D6 output, motor output as zap with 600R -> 150R, zap output, brake output, feed/clear input, A2//IORQ//WR//RD/D1/D2 input cells). Duplicate drawing.

### 117: 10 - ULA 1026 Logic 1 Issue 1 310381.pdf

- **Catalogue:** PRN-FER-SCH-117; dated 1981-03-31; Logic Diagram; Ferranti; chip 1026 (Printer).
- **Catalogue description:** Top level logic diagram of ULA 1026 (ZX Printer ULA)
- **Pages:** 1. **Tier:** B.
- **Contents:** Ferranti CAD logic diagram "ULA-1026", Dwg LD6611/ULA1026/1, issue 1 31/3/81: same as 106 (ZX Printer ULA logic). Duplicate copy.

### 118: 11 - Spectrum ULA 5C112 Folder.pdf

- **Catalogue:** GEN-FER-FOL-118; dated UNDATED; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** Physical folder that contained docs 107-116
- **Pages:** 1. **Tier:** D.
- **Contents:** Photo of the buff folder "SPECTRUM ULA 5C112" (held 108-117). No content.

## ZX81 software (folder 129)

### 119: 1 - ZX Printer Paper Code.pdf

- **Catalogue:** ZX81-???-COD-119.0; dated UNDATED; Code; UNKNOWN.
- **Catalogue description:** A ZX Printer printout on thermal paper showing ZX81 program listiings (code)
- **Pages:** 5. **Tier:** C.
- **Contents:** ZX Printer thermal paper printouts (5 strips): ZX81 BASIC listings: "HEX M/C PROGRAMMER", "HEX LOADER/PRINTER", "STANDARD M/C PROGRAMMER", a dump/modify utility, "ETCH-A-SKETCH" (PEEK(8192...) joystick/port reads at 8192+). Engineers' ZX81 tools, not ULA design.

### 120: 6 - Scan of ZX81 Programs Books.pdf

- **Catalogue:** ZX81-???-COD-120.0; dated UNDATED; Code; UNKNOWN.
- **Catalogue description:** Scans of some ZX81 programs/utilities and games
- **Pages:** 10. **Tier:** C.
- **Contents:** Scans of pages 58-75 of a ZX81 program book (printed): ZX81 HEX LOADER/PRINTER, PRINT THE STACK POINTER routine, CONTENTS OF RAM, LINE RENUMBER, BOUNCER, SHOOT, FACTORS, STATISTICS, CLEAR NUMBERS (machine code), CLOCK (machine code that locks the clock to the TV frame counter), LIFE, SIMON, PLANET LANDER ("HC" prefixed titles). Software only.

### 121: 7 - Buffer Microshop ZX812 Stock List 021182.pdf

- **Catalogue:** ZX81-???-LIT-121.0; dated 1982-11-02; Literature; Buffer Micro Shop.
- **Catalogue description:** Stock list for "Buffer Micro Shop" in London
- **Pages:** 6. **Tier:** C.
- **Contents:** "BUFFER MICRO SHOP" (374A Streatham High Rd, London SW16) "ZX 81 STOCK LIST AT 2nd NOV. 1982" (6 pages): 1K/16K program cassettes, arcade/adventure games, business, books, hardware (keyboards, RAM packs, printers, sound boards...) with prices. Historical only.

### 122: 8 - ZX Printer Paper Adventure Game Code SCAN.pdf

- **Catalogue:** ZX81-???-COD-122.0; dated UNDATED; Code; UNKNOWN.
- **Catalogue description:** Scan of a ZX Printer printout of a ZX81 adventure game code listing
- **Pages:** 3. **Tier:** C.
- **Contents:** Scan of ZX Printer printout (3 long strips) of a ZX81 BASIC text adventure ("PERILOUS SWAMP"? / dragon, princess, wizard, magic ring, monsters). Software only.

### 123: 9 - ZX Printer Paper Adventure Game Code.pdf

- **Catalogue:** ZX81-???-COD-123.0; dated UNDATED; Code; UNKNOWN.
- **Catalogue description:** ZX Printer printout of a ZX81 adventure game code listing
- **Pages:** 3. **Tier:** C.
- **Contents:** ZX Printer printout of the same ZX81 adventure game as 122.0 (the original thermal paper rather than its scan).

### 124: 10 - Scan of ZX81 Ringbound Book.pdf

- **Catalogue:** ZX81-???-LIT-124.0; dated UNDATED; Literature; UNKNOWN.
- **Catalogue description:** Partial scan of a ringbound book on the ZX812
- **Pages:** 11. **Tier:** B.
- **Contents:** Partial scan of a ringbound ZX81 book (11 pages, pp 96-114): "CHAPTER FOUR - THE MONITOR": hexadecimal, monitor routines and entry points of the ZX81 8K ROM (RST 0008 error, RST 0010 print, 0038 interrupt handles lines of the TV display, 0066 NMI routine in SLOW mode, keyboard scan at 02BB, LOAD/SAVE routines, character generator at 1E00-1FFF), programs (hex display, character display, character generator display), and a disassembled listing of the ZX81 8K ROM (0000-0C29). Third-party literature.

### 125: 11 - MC Data Interface Demo Example Code.pdf

- **Catalogue:** ZX81-???-COD-125.0; dated UNDATED; Code; UNKNOWN.
- **Catalogue description:** Machine code data interface code
- **Pages:** 2. **Tier:** C.
- **Contents:** Z80 assembler (SP-2102) listing "M/C DATA INTERFACE EXAMPLE" (2 pages, with a stapled ZX Printer slip of the BASIC driver): sets an ADC pointer at 2000H, selects channel and starts conversion, delay loop, reads ADC at 2004H, stores result; transfers channel readings to DAC1 (2000H) and DAC2 (2004H?). An analogue I/O board for the ZX81 mapped at 8192 (2000H). (Sheet lists this as "...Joystick Demo Example Code 040382"; the file is "11 - MC Data Interface Demo Example Code.pdf".)

### 126: 12 - ZX Printer Paper Hex MC Programmer Code.pdf

- **Catalogue:** ZX81-???-COD-126.0; dated UNDATED; Code; UNKNOWN.
- **Catalogue description:** Thermal printer print of machine code program
- **Pages:** 1. **Tier:** C.
- **Contents:** ZX Printer strip: a REM line holding machine code (shown as tokens), then the HEX M/C PROGRAMMER BASIC (commands 6 next, 7 previous, M modify, S stop, R run; start address 16514). Software only.

### 127: 13 - ZX81 Joystick Demo Assembly Code 040382.pdf

- **Catalogue:** ZX81-???-COD-127.0; dated 1982-03-04; Code; UNKNOWN.
- **Catalogue description:** ZX81 Code for a Joystick Demo
- **Pages:** 6. **Tier:** C.
- **Contents:** Z80 assembler (SP-2102) listing "ZX81 JOYSTICK DEMO, REV 003, DATE 4 MAR 82" (6 pages): reads two ADC channels (analogue joystick) via the 2000H data interface, scales X/Y to screen coordinates (0-31, 0-23), plots a blinking cursor in the ZX81 display file (DFILE at 400CH), symbol table.

### 128: 14 - ZX81 Joystick Demo Assembly Code Handwritten.pdf

- **Catalogue:** ZX81-???-COD-128.0; dated UNDATED; Code; UNKNOWN.
- **Catalogue description:** ZX812 hand written and annotated assembly code for a joystick demo
- **Pages:** 8. **Tier:** C.
- **Contents:** Handwritten (pencil) coding sheets of the same ZX81 joystick demo (8 pages): addresses, opcodes, labels, mnemonics and comments; hex dump table; flowcharts ("START", "ROUTINE TO BLINK CURSOR"). The draft of 127.0.

### 129: 15 - ZX81 Software Folder.pdf

- **Catalogue:** ZX81-FER-FOL-129.0; dated UNDATED; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** Physical folder that contained docs 119-128
- **Pages:** 1. **Tier:** D.
- **Contents:** Photo of the green folder "ZX81 - SOFTWARE" (held 119-128). No content.

## ZX81 memory (folder 142)

### 130: 1 - Sinclair ZX80 Assembly Instructions.pdf

- **Catalogue:** ZX80-SIN-LIT-130.0; dated 1980.0; Literature; Sinclair.
- **Catalogue description:** Scan of ZX80 assembly instruction as provided with the ZX80 kit
- **Pages:** 4. **Tier:** C.
- **Contents:** Sinclair ZX80 "assembly instructions" leaflet as supplied with the kit (4 pages): preparation, precautions, component list with resistor colour codes, assembly, suggested construction order, testing, power supply, service; component location drawing; ZX80 circuit diagram (TTL/CMOS-based, pre-ULA: Z80, ROM, 2114 RAM, 74 series logic, video and keyboard). Published literature.

### 131: 2 -Sinclair ZX81 Assembly Instruction.pdf

- **Catalogue:** ZX81-SIN-LIT-131.0; dated 1981.0; Literature; Sinclair.
- **Catalogue description:** Scan of ZX81 assembly instruction as provided with the ZX81 kit
- **Pages:** 4. **Tier:** C.
- **Contents:** Sinclair ZX81 "ASSEMBLY INSTRUCTIONS" leaflet from the kit (4 pages): preparation, precautions, component identification and list, circuit board assembly, testing, fault finding, case assembly, power supply, service; the ZX81 circuit diagram (IC1 ULA 2C158/2C184, Z80A, ROM, 2114 or 4118 RAM, modulator) and Fig 6 component layout of the ZX81 issue one board. Published literature.

### 132: 3 - ZX Printer Paper ZX81 Test Program Code.pdf

- **Catalogue:** ZX81-???-COD-132.0; dated UNDATED; General; UNKNOWN.
- **Catalogue description:** ZX Printer printout of some test code
- **Pages:** 1. **Tier:** C.
- **Contents:** ZX Printer strip "ZX81 TEST PROG" (pen; "A = 16514"): BASIC test program: USR A machine-code check (=182), SQR test, keyboard test (press each key of each row in turn, compares INKEY$ against expected strings, final "ZXCV..." row), then SLOW/SCROLL printing "OK" - a ZX81 production/functional test program.

### 133: 4 - Radio and Electronics World Magazine Article on ZX81 SCAN Aug 1982.pdf

- **Catalogue:** ZX81-???-LIT-133.0; dated 1982-08-01; Literature; Radio and Electronics World.
- **Catalogue description:** Scan of Radio and Electronics World magazine article "Understanding the ZX81 display file"
- **Pages:** 3. **Tier:** B.
- **Contents:** Scan of a Radio & Electronics World article (August 1982): "UNDERSTANDING THE ZX81 DISPLAY FILE" by Allen Pardoe (display file organisation, collapsed vs full display file below/above 3.25K RAM, D-FILE pointer at 16396/16397, example programs and a hex loader), plus the start of a review "THE GSC..." (a signal generator). Third-party literature, useful for ZX81 display emulation context.

### 134: 5 - Maplin Magazine Article on ZX81 Full Size Keyboard SCAN June 1982 and KB Kit Notepdf.pdf

- **Catalogue:** ZX81-???-LIT-134.0; dated 1982-06-01; Literature; Maplin Magazine.
- **Catalogue description:** Scan of Maplin magazine article "Full Size Keyboard for ZX81 Micro Computer"
- **Pages:** 4. **Tier:** C.
- **Contents:** Scan of a Maplin Magazine article (June 1982): "FULL-SIZE KEYBOARD FOR ZX81 MICRO-COMPUTER" by Dave Goodman (43-key keyboard with single-key graphics/function/shift lock: PCB overlay, circuit diagram with 4000-series CMOS latches and LEDs), and a typed "ZX81 KEYBOARD KIT AMENDMENT" correcting the connection instructions (two flexi-cable 5-way and 8-way connectors). Third-party add-on.

### 135: 6 - Pencil Diagram of Possibly a ZX81 Memory Expansion Board.pdf

- **Catalogue:** ZX81-???-SCH-135.0; dated UNDATED; Schematic/Diagrams; UNKNOWN; chip ZX81 Memory Expansion.
- **Catalogue description:** A pencil sketch on squared paper of what appears to be a layout for a ZX81 memory expansion of some kind
- **Pages:** 1. **Tier:** B.
- **Contents:** Pencil drawing on green graph paper: a dense wiring/stripboard layout, rows of ICs with red jumper wires, edge connector signals along the bottom (5V, D7, D0-D6, A0-A15, /MREQ?, /RD, /WR, /RFSH...), a 4-pin crystal/oscillator block ("FX32?"), resistors R1-R2, C1-C2. Probably a ZX81 memory expansion board layout (as the sheet says); design detail not legible at preview size.

### 136: 7 - ZX81 Keyboard Pencil Sketch.pdf

- **Catalogue:** ZX81-???-SCH-136.0; dated UNDATED; Schematic/Diagrams; UNKNOWN; chip ZX81 Keyboard.
- **Catalogue description:** A pencil sketch of the ZX81 keyboard layout
- **Pages:** 1. **Tier:** B.
- **Contents:** Pencil and red pen "ZX81 KEYBOARD (BACK VIEW)" on squared paper: the 40-key matrix wired to 8 diode-isolated address lines (A8-A15, "NUN"? group) and 5 KB data lines; rows 1-0, Q-P, A-NEWLINE, SHIFT-SPACE.

### 137: 8 - Scan of Ringbound book on Machine Code.pdf

- **Catalogue:** ZX81-???-LIT-137.0; dated UNDATED; Literature; UNKNOWN.
- **Catalogue description:** A scan of a page of a ringbound book on machine code, with some pencil notes
- **Pages:** 1. **Tier:** B.
- **Contents:** One page (p167, Chapter 26 "Using machine code") of the Sinclair ZX81 BASIC Programming manual with pen notes: USR, IY/I must be 4000h and 1Eh on return, display uses A', F', IX, R; diagram of the ZX81 rear edge connector (underside 1B-23B: 5V, 9V, slot, 0V, /0?, A0-A15, /ROMCS; top 1A-23A: D7-D0 (D0'), /RAMCS, slot, /INT, /NMI, /HALT, /MREQ, /IORQ, /RD, /WR, /BUSAK, /WAIT, /BUSRQ, /RESET, /M1, /RFSH). Pen: "conn. 0.1 inch pitch, board 80th thick, key 60th".

### 138: 9 - Scan of Ringbound book - ZX81 Photo.pdf

- **Catalogue:** ZX81-???-LIT-138.0; dated UNDATED; Literature; UNKNOWN.
- **Catalogue description:** A scan of a page of a ringbound book showing a photo of a ZX81 assembled PCB
- **Pages:** 1. **Tier:** C.
- **Contents:** One page (p162, Chapter 25) of the Sinclair ZX80/ZX81 manual: labelled photo of an assembled board: UHF/VHF modulator, voltage regulator, SCL (dogsbody) = the ULA, CPU (brains), ROM (manual), RAM (note pad). Literature only.

### 139: 10 - Pencil Notes on ZX81 Memory Usage.pdf

- **Catalogue:** ZX81-???-NOT-139.0; dated UNDATED; Notes; UNKNOWN.
- **Catalogue description:** A pencil table of "ZX81 memory usage"
- **Pages:** 1. **Tier:** B.
- **Contents:** Pen table "ZX81 MEMORY USAGE": for each 4K block (A15-A12 = 0..15: 0, 4K, 8K ... 60K) whether IORQ RD/WR and MREQ RD/WR are used (ticked): I/O reads and writes are decoded at every address; memory reads at 0-4K and 4-8K (ROM), memory read and write at 16K (the 1K/16K RAM), and memory read at 48K (C000-CFFF: the display file echo executed via A15 during display - M1 fetches with A15 set); all else unused. A ZX81 memory decode map.

### 140: 11 - Hand drawn ZX81 Dynamic RAM Logic.pdf

- **Catalogue:** ZX81-???-SCH-140.0; dated UNDATED; Schematic/Diagrams; UNKNOWN; chip ZX81 Memory Expansion.
- **Catalogue description:** A pen sketch of "Sinclair ZX81 Dynamic RAM" logic diagrams
- **Pages:** 2. **Tier:** B.
- **Contents:** Pen sketch "Sinclair ZX81 Dynamic RAM" (2 pages): a 16K DRAM pack design: 74LS157 address multiplexers (A0-A13 -> MA0-MA6), /RAS and /CAS generation from /MREQ, /RFSH, A14, /RD, /WR with 74LS00/74S51 gates and an RC delay, 8x 4116 ("data lines can be swapped around"); p2 "FX3280?" a voltage converter for the -5V/+12V rails (diodes, inductor, capacitors).

### 141: 12 - Hand drawn ZX81 Dynamic RAM Logic with Pencil Notes.pdf

- **Catalogue:** ZX81-???-SCH-141.0; dated UNDATED; Schematic/Diagrams; UNKNOWN; chip Spectrum Test Box.
- **Catalogue description:** A pen sketch of "Sinclair ZX81 Dynamic RAM" logic diagrams with some more pencil notes
- **Pages:** 2. **Tier:** B.
- **Contents:** Same "Sinclair ZX81 Dynamic RAM" sketch as 140.0 with extra pencil notes: page 1 notes at the bottom (IC numbering, refresh: "RAS only refresh during the M1/RFSH cycle"? partly legible), page 2 the "Mullard FX3280" converter with core/turns notes. (Sheet says Spectrum Test Box in the chip column - that is wrong; it is the ZX81 RAM pack.)

### 142: 13 - ZX81 Memory Folder.pdf

- **Catalogue:** ZX81-FER-FOL-142.0; dated UNDATED; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** Physical folder that contained docs 130-141
- **Pages:** 1. **Tier:** D.
- **Contents:** Photo of the buff folder "ZX81 MEMORY" (held 130-141). No content.

## ULA 6C001 functional test box (folder 155)

### 143: 1 - Plastic Wallet Containing all documents.pdf

- **Catalogue:** SPEC-FER-FOL-143.0; dated 1983-06-21; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** Plastic wallet which contains some of the following documents, ink has transferred to the plastic
- **Pages:** 1. **Tier:** C.
- **Contents:** Photo of a plastic wallet over doc 144 (Spectrum Test Box Mk1 drawing), "21 JUN 83". The wallet that held 144-154.

### 144: 2 - ULA Test Box Drawing Mark 1 120683.pdf

- **Catalogue:** SPEC-FER-SCH-144.0; dated 1983-06-21; Drawing; Ferranti; chip Spectrum Test Box.
- **Catalogue description:** Annotated drawing of the Spectrum Test Box Mk 1
- **Pages:** 1. **Tier:** C.
- **Contents:** Pen drawing "SPECTRUM TEST BOX MK1" (21 Jun 83, not to scale): a box holding a Spectrum Issue 3 PCB with a 40-pin Textool ZIF test socket for the ULA, cassette recorder mounted flush, coaxial socket for TV, loudspeaker holes, mains fuse/switch/neon, power supply, and a 7x2 keypad (1-7, LOAD, ", ENTER, SYM SHIFT, 0, CASS START/STOP, ON/OFF; the last two latching illuminated). A production ULA functional tester built from a Spectrum.

### 145: 3 - ULA Test Box Wiring Diagram 210683.pdf

- **Catalogue:** SPEC-FER-SCH-145.0; dated 1983-06-21; Drawing; Ferranti; chip Spectrum Test Box.
- **Catalogue description:** Wiring diagram of the Spectrum Test box
- **Pages:** 1. **Tier:** C.
- **Contents:** Pen "SPECTRUM TEST BOX WIRING DIAGRAM" (21 Jan 83?): mains, power supply (+Vs, -Vs, +5V) switched by a relay with a latching push button A to the Spectrum 48K Issue 3 (+12V at R62, -5V at D12, +5V at the 7805 output), EAR from the cassette, cassette remote via latching button B, modulator output to the coax socket, the 7x2 keypad into the 5-way and 8-way keyboard connectors.

### 146: 4 - Notes on ULA test box.pdf

- **Catalogue:** SPEC-FER-NOT-146.0; dated UNDATED; Notes; Ferranti.
- **Catalogue description:** Notes on using the Spectrum Test Box
- **Pages:** 1. **Tier:** C.
- **Contents:** Pen "SPECTRUM TEST BOX - NOTES ON CONSTRUCTION": mount the cassette flush with straps so it cannot be removed and its volume/tone are inaccessible; move the modulator under the PCB; support the PCB near the test socket; remove the 7805 and heatsink and feed +5V to its output pin; remove R62 (15R) and feed +12V after it; remove D12 and feed -5V to its anode; note C47 and R54 may need changing so that "the -5V supply should be applied before or simultaneously with the +5V and +12V supplies, and removed last"; put all ICs in sockets.

### 147: 5 - ULA Test Box Interface Schematic 050883.pdf

- **Catalogue:** SPEC-FER-SCH-147.0; dated 1983-08-05; Schematic; Ferranti; chip Spectrum Test Box.
- **Catalogue description:** Pencil drawing of Spectrum Test Box
- **Pages:** 1. **Tier:** C.
- **Contents:** Pencil schematic "SPECTRUM TEST BOX" 5 Aug 83: an interface between a master Spectrum PCB and the slave (test) Spectrum: 74LS138 decoding /IORQ, /WR, A5-A7 (port write) on the master; two 74LS273 latches taking D0-D7; 74221 monostables (30 ms, 1 ms); four CD4066 analogue-switch packages wired across the slave's keyboard matrix (KB1/KB2 lines) to "press" keys "0"-"7", LOAD (J), " (P), ENTER, Y, SPACE, SHIFT, RUN?; a 741 amplifier from the master MIC to the slave EAR; a reset push button to /RESET (A20). The master Spectrum drives the slave's keyboard and tape input to run tests automatically.

### 148: 6 - ULA Test Box Modification.pdf

- **Catalogue:** SPEC-FER-SCH-148.0; dated UNDATED; Schematic; Ferranti; chip Spectrum Test Box.
- **Catalogue description:** Notes and schematic of a Spectrum test box modification
- **Pages:** 1. **Tier:** C.
- **Contents:** Pen "SPECTRUM TEST BOX MODIFICATION": a 74221 monostable (47K, 1 uF) between LS00 pin 11 and 4066 pin 5 (pulse-stretching one key press), and the key map of the master's output ports: OUT 63: bits 1,2,4,...,128 -> keys 0-7; OUT 95: 1 LOAD (J), 2 SHIFT+P (= "), 4 ENTER, 8 Y, 16 SPACE, 32/64/128 not connected.

### 149: 7 - Test Prog Code and Assembly.pdf

- **Catalogue:** SPEC-FER-COD-149.0; dated UNDATED; Code; Ferranti.
- **Catalogue description:** Code and notes for Spectrum test box program
- **Pages:** 3. **Tier:** C.
- **Contents:** "Test Prog Code and Assembly" (3 pages): ZX Printer slip of a BASIC loader (REM, CLEAR 49151, INPUT "Test Prog. Name", USR 23760, PEEK 23832 check, "Loading Error"..., save via GOSUB 9000) stuck on a sheet with hand-assembled Z80 (SCF, LD A,0, LD IX,HDES, LD DE,0011, CALL 0556 (ROM LD-BYTES), LD (CHKSM),HL ...; SAVE routine calling 04C2 (SA-BYTES)), a label table (LOAD 5C00 = 23760, FFD, CHKSM, FL, LDF, HDES C000 = 49152, SAVE...), and "MASTERPROG" structure (10 REM load & save machine code -> codefile; 20 load routine; 110 control ...; 8999 STOP; 9000 save routine). The master-side test program that loads test tapes and checks results.

### 150: 8 - Program for transferring BASIC prog from one spectrum to another.pdf

- **Catalogue:** SPEC-FER-COD-150.0; dated UNDATED; Code; Ferranti.
- **Catalogue description:** Code for transferring a program from one spectrum to another
- **Pages:** 3. **Tier:** C.
- **Contents:** "Program for transferring BASIC prog from one Spectrum to another" (3 pages): photocopy of the same BASIC slip annotated "...: original program for transferring a BASIC program from one Spectrum to another", the MASTERPROG M/C LOAD/SAVE listing and structure (same as 149).

### 151: 9 - SCAN of 5.pdf

- **Catalogue:** SPEC-FER-SCH-151.0; dated 1983-08-05; Schematic; Ferranti; chip Spectrum Test Box.
- **Catalogue description:** Scan of document 147
- **Pages:** 1. **Tier:** C.
- **Contents:** Photocopy (scan) of 147: "SPECTRUM TEST BOX", 5 Aug 83 (same master/slave keyboard and EAR interface schematic).

### 152: 10 - SCAN of 6.pdf

- **Catalogue:** SPEC-FER-SCH-152.0; dated UNDATED; Schematic; Ferranti; chip Spectrum Test Box.
- **Catalogue description:** Scan of document 148
- **Pages:** 1. **Tier:** C.
- **Contents:** Scan of 148 (test box modification, OUT 63 / OUT 95 key map).

### 153: 11 -Circuit to Join two spectrums for transferring a BASIC program.pdf

- **Catalogue:** SPEC-FER-SCH-153.0; dated UNDATED; Schematic; Ferranti; chip Program Transfer Between Spectrums.
- **Catalogue description:** Sketch of circuit to join to spectrums together for transferring a program
- **Pages:** 2. **Tier:** C.
- **Contents:** Pencil "Circuit to join two Spectrums for transferring a BASIC program" (2 pages): a 741 op-amp amplifier (+12 V, 10K, 270K, 22 uF) from one Spectrum's MIC to the other's EAR; block diagram "TAPE -> E SPEC 1 M -> interface -> E SPEC 2": load tape into Spec 1, then SAVE on Spec 1 and LOAD on Spec 2 via the interface.

### 154: 12 - Instructions and Code to produce test tape.pdf

- **Catalogue:** SPEC-FER-COD-154.0; dated 1983-10-03; Code; Ferranti.
- **Catalogue description:** Instructions and code to produce test tape for spectrum test box
- **Pages:** 4. **Tier:** A.
- **Contents:** "Instructions and code to produce test tape" (4 pages, 3.10.83): p1 "TO PRODUCE TEST TAPE": 1. load MASTPROG 2 program; 2. load "ulatest1" basic program into memory via the MASTPROG program with GOTO 18; 3. save MASTPROG and ulatest1 programs on test tape with GOTO 9900. p2 MASTPROG REV.2 listing (master control program: OUT 63/95 key presses with delays, COLOUR BAR TEST, BORDER TEST, BEEP TEST, SAVE TEST, each waiting for Y/R keys; save routine at 9000/9900). p3 "6C001 TEST PROGRAM REV.1 30 SEP 83" (the slave program "ulatest1"): colour bars with PAPER/INK 0-7 at BRIGHT 1 and 0 and a FLASHING text ("If colours are ok and this text is FLASHING then press Y"); BORDER 7 then border colours selected by keys 0-7 ("Check BORDER colours"); "Listen to these sounds": BEEP .4,n for n=0..50 step 10; "Watch the red and pale blue stripes on the edge of the screen": SAVE "p" DATA B$() (the SAVE border stripes and MIC output test); then "TEST PASSED". p4 MASTPROG REV.3 3.10.83 ("not used"). A functional ULA test using only BASIC: colours, bright, flash, border, beeper, SAVE.

### 155: 13 - ULA 6C001 Functional Test Box Folder.pdf

- **Catalogue:** SPEC-FER-FOL-155.0; dated UNDATED; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** Physical folder that contained docs 143-154
- **Pages:** 1. **Tier:** D.
- **Contents:** Photo of the blue "Challenge" folder "ULA 6C001 FUNCTIONAL TEST BOX" (held 143-154). No content.

## ZN401 (Sinclair flat-screen TV chip) test box (folder 168)

### 156: 1 - Internal Letter regarding request to produce ZN401 test box 251183.pdf

- **Catalogue:** TV-FER-MEM-156.0; dated 1983-11-25; Internal letter/memo; Ferranti.
- **Catalogue description:** Internal hand written letter regarding request to design and make a test box for the ZN401 chip
- **Pages:** 2. **Tier:** C.
- **Contents:** Handwritten internal Ferranti letter, 25 November 1983 (names redacted), "ZN401 TEST BOX" (2 pages): asked to provide engineering effort to produce several test boxes for the ZN401 (the Sinclair flat-screen TV chip) so production can start; IC Applications Dept to take responsibility for producing and commissioning the ZN401 test boxes until handed over to the IC test department; design, procurement, PCB layout, commissioning, maintenance; named engineers; direct technical data to the assigned engineer.

### 157: 2 - Top view drawing of test box power supply.pdf

- **Catalogue:** TV-FER-SCH-157.0; dated UNDATED; Drawing; Ferranti; chip Pocket TV Test Box.
- **Catalogue description:** A top view drawing of the Sinclair TV Test Box Power Supply Unit (PSU)
- **Pages:** 1. **Tier:** C.
- **Contents:** Pen "TOP VIEW P.S.U. SINCLAIR TV TEST BOX": component layout of the test-box PSU board: relays RL5-RL8, ZN424 op-amp, transistors T1-T7, preset pots for 4.5 V, 4.4 V, 3.9 V and 6.5 V, 50R current-set, LED; connections 12V, /HF6, 5V, GND, 20K GND, VCC pin 12, "high for supply off".

### 158: 3 - Top view drawing of test box.pdf

- **Catalogue:** TV-FER-SCH-158.0; dated UNDATED; Drawing; Ferranti; chip Pocket TV Test Box.
- **Catalogue description:** A top view drawing of the Sinclair TV Test Box
- **Pages:** 1. **Tier:** C.
- **Contents:** Pen "TOP VIEW" of the TV test box main board: Test 2, 3, 5, 8 areas: ZN424 comparators with 20K pots, 74LS30, 7400, 74122, AD536 RMS converter, LM324, pins 3, 6, 9, 11, 14, 17 of the device under test, HF1-HF13 outputs, two 16-pin sockets (HF socket, socket from comparators); a test-limit table (Test 5 1.5, AGC 1.5/2.5, 3.52, 2.88, 3.3, 2.7, Vref).

### 159: 4 - Test box power supply schematic 121083.pdf

- **Catalogue:** TV-FER-SCH-159.0; dated 1983-10-12; Schematic; Ferranti; chip Pocket TV Test Box.
- **Catalogue description:** A pen drawn schematic of the Sinclair TV Test Box PSU
- **Pages:** 1. **Tier:** C.
- **Contents:** Pen schematic "SINCLAIR TV TEST BOX - POWER SUPPLY" (TV TEST ISSUE 1 30/9/83; 12 Oct 1983): regulated device supply from +12 V: ZN458 references, ZTX300/450/500 transistors, presets SET 6.5/4.5/4.2/3.9 V switched by RL5-RL7, current limit set to 35 mA (R18, 50R), ZN424 comparator producing /HF6 (overcurrent fail) with red LED, output Vcc pin 12, "high for supply off".

### 160: 5 - Test box relays 4A 4B 4C driver schematic 300983.pdf

- **Catalogue:** TV-FER-SCH-160.0; dated 1983-09-30; Schematic; Ferranti; chip Pocket TV Test Box.
- **Catalogue description:** Pen schematic of "Relay Driver for Attenuator Relays" for Sinclair TV Test Box
- **Pages:** 1. **Tier:** C.
- **Contents:** Pen "Relay driver for attenuator relays 4A, 4B, 4C" (TV TEST ISSUE 1 30/9/83): ZN74L30 gate on decoder lines 2,4-10 driving three ZTX300 transistors (12 V coils, LED).

### 161: 6 - Test box relay 1-3 5-9 schematics 300983.pdf

- **Catalogue:** TV-FER-SCH-161.0; dated 1983-09-30; Schematic; Ferranti; chip Pocket TV Test Box.
- **Catalogue description:** Pen schematic of relay drivers for Sinclair TV Test Box
- **Pages:** 1. **Tier:** C.
- **Contents:** Pen relay drivers (TV TEST ISSUE 1 30/9/83): typical driver for relays 1, 2, 5, 6, 7, 8 (walking-zero input from the 4-16 decoder, ZN74L30, ZTX300, LED); driver for relays 3 and 9 (decoder lines 6-10: relay 9 625/525 comp sync, relay 3 625/525 RF signal).

### 162: 7 - Test box Wiring Attenuator 300983.pdf

- **Catalogue:** TV-FER-SCH-162.0; dated 1983-09-30; Schematic; Ferranti; chip Pocket TV Test Box.
- **Catalogue description:** Pen schematic TV Test box Attenuator
- **Pages:** 1. **Tier:** C.
- **Contents:** Pen "RF ATTENUATOR SET TO -33dB (~1/44 @ 230 MHz)" (TV TEST ISSUE 1 30/9/83): UK/US 75R inputs selected by RL3, coaxial relays RL4A/B/C switching a 20+10+3 dB 50R attenuator in or out, 33 pF and 50R carbon resistor into the device IF input (pin 19) and IF ground (pin 18); RL3/RL4 are coaxial 50R relays with 12 V coils; wire colours.

### 163: 8 - Test box test circuits.pdf

- **Catalogue:** TV-FER-SCH-163.0; dated 1983-11-02; Schematic; Ferranti; chip Pocket TV Test Box.
- **Catalogue description:** Pen schematics related to TV Test Bod
- **Pages:** 1. **Tier:** C.
- **Contents:** Pen "SINCLAIR TV TEST BOX - TESTS 3, 5, 8 & 9 CIRCUITS": test 3 window comparators (ZN424 x4, 74LS30 -> HF3) on device pins 14 (3 V: 3.3/2.7 V limits) and 9 (3.2 V: 3.52/2.88 V); test 5 set lock range "pin 3 > 1.5 V" (ZN424, TL084, 7400 -> HF5, HF5'' sound); tests 8 and 9 EHT pulses on pin 6 into a 74122 monostable (1.4 ms): HF10 high when EHT exists, HF9 high when it does not.

### 164: 9 - Test box sound and AGC circuits 181183.pdf

- **Catalogue:** TV-FER-SCH-164.0; dated 1983-11-18; Schematic; Ferranti; chip Pocket TV Test Box.
- **Catalogue description:** Pen schematics of AGC and SOUND circuits related to TV Test Box
- **Pages:** 1. **Tier:** C.
- **Contents:** Pen "SINCLAIR TV TEST BOX - SOUND & AGC CIRCUITS" 18/11/83: AGC range (pin 17: test 1 AGC must be < 2.5 V, test 8 > 1.5 V; ZN424 comparators -> HF8, HF1); sound (pin 11 via an AD536A RMS-to-DC converter; test 2 must be < 0.2 V, tests 4, 5, 7 must be > 1.5 V; comparators -> HF2, HF4, HF5', HF7).

### 165: 10 - Test Box sequencer logic 121083.pdf

- **Catalogue:** TV-FER-SCH-165.0; dated 1983-10-12; Schematic; Ferranti; chip Pocket TV Test Box.
- **Catalogue description:** Pen schematic of Sinclair TV Test Box Sequencer Logic
- **Pages:** 1. **Tier:** C.
- **Contents:** Pen "SINCLAIR TV TEST BOX - SEQUENCER LOGIC" 12 Oct 1983: 74LS00/74LS10 start latch, a chain of 74121 monostables (A 1.5 ms, B ~200 ms, C 1.5 ms STROBE) driving a 74163 counter (test number) into a 74154 4-to-16 decoder (walking zero to the relay drivers) and a 7447 + 7-segment "TEST NUMBER" display; reset and sync button (pins 21/22 on the sep board); component values.

### 166: 11 - Test box pass fail logic 121083.pdf

- **Catalogue:** TV-FER-SCH-166.0; dated 1983-10-12; Schematic; Ferranti; chip Pocket TV Test Box.
- **Catalogue description:** Pen schematic of Sinclair TV Test Box Pass/Fail logic
- **Pages:** 1. **Tier:** C.
- **Contents:** Pen "SINCLAIR TV TEST BOX - PASS/FAIL LOGIC" 12 Oct 1983: walking-zero test lines '1'-'10' from the sequencer gated with HF1-HF9 results (74LS04, 74LS00, 74LS30), strobed by C (STROBE) into a fail latch (74LS10/74LS00) driving a red FAIL lamp, pass latch to a green PASS lamp, "VIDEO FAIL" push button, extension inputs, HIGH SUPPLY OFF output.

### 167: 12 - Test box relay instructions 280983.pdf

- **Catalogue:** TV-FER-DAT-167.0; dated 1983-09-30; Schematic; Ferranti.
- **Catalogue description:** Sinclair TV Test Box relay instructions
- **Pages:** 1. **Tier:** C.
- **Contents:** Typed "RELAYS" table, TV TEST ISSUE 1 30/9/83, "SINCLAIR TV TEST BOX RELAYS 28th September 1983": RL1 A,B sound off/on (die-cast box 1); RL2 British 6 MHz / German 5.5 MHz (sound intercarrier, in Philips tuner); RL3 625 PAL / 525 NTSC (ground plane); RL4 A,B,C 100 uV / 10 mV input; RL5 Vcc 6.5/4.5 V; RL6 6.5/4.4 V; RL7 6.5/3.9 V (PSU); RL8 35 mA current limit / no limit; RL9 625/525 comp sync (die-cast box 2); and the matrix of which relays close for tests 0-10. Relay 8 normally closed.

### 168: 13 - ZN401 Test Box Folder.pdf

- **Catalogue:** TV-FER-FOL-168.0; dated UNDATED; Archival Folder/Artifact; Ferranti.
- **Catalogue description:** Physical folder that contained docs 156-167
- **Pages:** 1. **Tier:** D.
- **Contents:** Photo of the pink "Challenge" folder "ZN401 TEST BOX" (held 156-167). No content.
