<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Ferranti archive and the Sinclair ULAs

In October 2026, Happy Little Diodes released 169 documents from Ferranti, the company that made the
Sinclair ULAs, as the *Ferranti Archives 2026*. They are the first hardware-level documents about these chips
ever published:
- gate-level logic drawings of the ZX81, Spectrum and Spectrum 128 ULAs;
- the cell circuits and timing diagrams;
- the test programs;
- the memos and lab reports from production.

This document is our own analysis: what the documents establish, how that compares with Vitrine's emulation
today, and what to do about it. Each document is described in
[`ferranti/index.md`](ferranti/index.md); numbers like **(017)** below refer to it.

**The scans are not in the repository.** They are released for non-commercial, educational and archival use
only, so they stay local and gitignored in `docs/ferranti/`. Nothing here reproduces a drawing. These are
facts about the hardware, in our words, with the document they come from.

## Contents

1. [What there is](#1-what-there-is)
2. [The ULA family tree](#2-the-ula-family-tree)
3. [The Spectrum ULA (5C102, 5C112, 6C001)](#3-the-spectrum-ula-5c102-5c112-6c001)
4. [The Spectrum 128 ULA (7K010)](#4-the-spectrum-128-ula-7k010)
5. [The board around the ULA](#5-the-board-around-the-ula)
6. [Other machines and peripherals](#6-other-machines-and-peripherals)
7. [Vitrine against the documents](#7-vitrine-against-the-documents)
8. [Follow-up work](#8-follow-up-work)

## 1. What there is

| Group | Documents | Use to Vitrine |
|---|---|---|
| **Spectrum ULA logic** | 6C001 top level at issues 2 and 3, and the Mk7 copy (020, 017, 018); 5C102, 5C102 Mk3 and 5C112 top level (113, 114, 112); cell macros (014, 108); analogue and I/O cells (015, 016, 076, 109, 111) | The chip itself, gate by gate |
| **Spectrum ULA timing** | The 1981 block design (070); the video-cycle diagram (073); the 5C102 timing diagrams 1-4 and the counter plots (077-081); the system timing (051) | Fetch order, line and field timing, the interrupt |
| **Spectrum ULA testing** | The 5C102 test program description (094); Membrain test vectors for the 5C114 and 6C001 (090-092); specifications and DC data (088, 089, 093, 097) | Plain descriptions of contention, the ports and the output levels |
| **Production history** | Returns, keyboard failures, DRAM timing studies, the R57 refresh dispute, Timex correspondence (038-066) | Context; some timing facts |
| **Spectrum 128** | 7K010 top level (022, 084), cells (083, 085), datasheet and pinout (028, 030, 086), change request (034), returns (031, 035), 128 board schematics (021, 023, 026, 027) | The 128 ULA |
| **ZX81 / TS1000** | ULA logic 2C158, 2C184, 2C210 (105, 011, 102), cells (103), the Timex TS1000 specification (096), memory map notes (139), RAM pack designs (140, 141) | A future ZX81 core |
| **Peripherals** | ZX Printer ULA 1026 logic and cells (106, 117, 010, 116) and printer circuit (012); ULA 1050, probably the Interface 2 (115); Interface 1 and Microdrive schematics (001-009b); Kempston disc interface (099) | Future devices |
| **Other** | Spectrum test boxes (143-154), the ZN401 TV-chip test box (156-168), ZX81 software and literature (119-138), folder photos | Context only |

## 2. The ULA family tree

Ferranti drew the lineage itself (048), and the dates come from the drawings:

```
Spectrum, UK PAL:  5C102 (Dec 1981 - Mar 1982, Mk3 at issue 6)
                     -> logic change -> 5C112 (June 1982, Issue 2 boards)
                     -> 6C version   -> 6C001 (Aug 1982 onward; Mk3 ... Mk5)
                     -> new oscillator  -> 6C001 Mk6
                     -> custom delays   -> 6C001 Mk7 (agreed 29 Sept 1983)
Spectrum, USA NTSC: 5C112 -> logic change -> 5C114
                     6C011 Mk2 -> new oscillator -> Mk3 -> delays -> Mk4 (1984)
Spectrum 128:      7K010 ("Project Derby", 1985-86; Mk5 returns; -6 changes requested)
ZX81 / TS1000:     2C158 (1980) -> 2C184 (1981) -> 2C210 (1982)
```

The Mk7 6C001 differs from earlier marks only in DRAM timing:
- Ferranti's telex of 23 Sept 1983 (048) proposed four inverters on /CAS (about 10 ns) and two on ADSEL, the
  DRAM row/column select.
- The Mk7 copy of the drawing (018) marks exactly those gates in red.

None of this changes behaviour visible to software. For emulation, the 6C001 marks are one chip.

The 5C102 needed an external fix, the "dead cockroach" (075, 068). A 74LS00 forces the ULA's A14/A15 inputs
during I/O cycles: while /IORQ is low, the ULA sees A14 = 1 and A15 = 0.

## 3. The Spectrum ULA (5C102, 5C112, 6C001)

### 3.1 Clocks and the counter chain

The 1981 block design (070), the counter plots (081) and the test description (094) agree:

| Stage | Divides by | Rate | Meaning |
|---|---|---|---|
| Oscillator | | 14 MHz | |
| A | 2 | 7 MHz | The pixel clock |
| B, C, D, E | 16 | B = 3.5 MHz | B is the CPU clock |
| F, G | 4 | 109.375 kHz | One step is 32 T-states |
| H, I, J | 7 (counts 0-6) | 15.625 kHz | Line: 7 x 32 = **224 T-states** |
| K, L, M | 8 | | Character row line (0-7) |
| N-S | 39 (counts 0-38) | 50.08 Hz | Field: 8 x 39 = **312 lines** |
| T-X | 32 | ~1.565 Hz | **FLASH**: a 32-frame cycle, so it toggles every 16 frames |

- 312 x 224 = 69888 T-states per frame. The plots (081) mark this; the half frame, 34944, is also marked.
- **Counter reset is synchronous** (a note on 017 and 020). A test mode (094) clocks A-G and H-S separately,
  with the control pins in combinations the Z80 never produces.
- **The CPU clock is B, deliberately skewed** (073). Its high time is longer than its low time, by up to
  21 ns.

### 3.2 The frame

From the 5C102 timing diagram 4 (080) and the test description (094):
- **Lines 0-191 of the counter are the display.** Only the first 4/7 of each line is active, which is
  128 T-states. The rest of the line and lines 192-311 are border, blanking and sync.
- **The field sync** occupies counter lines 248-251 (TV lines 308-311 in the diagram's numbering, where
  counter line 0 is TV line 60).
- **The interrupt is one H step**, 32 T-states (9.14 µs, marked on the diagram). It starts when line 248
  begins, at H = 0.
- So the interrupt starts exactly **64 lines = 14336 T-states before the start of counter line 0**. It
  also falls at the same horizontal phase as the display window, so the well-known 14336 is a property of
  the decode itself.
- **N.INT, N.SYNC, N.BLANK, BURST, N.FIELD and VIDEN** are simple NOR decodes of the counter (017, 020).
  The test description says the same of the line and frame sync (094).
- **The PAL colour burst flips on alternate lines by counter bit K** (094): positive on even lines, and the
  V burst negative.

### 3.3 Video fetches

- **The fetch sequence** (051, 073, 077, 094): within the active window, the ULA takes the DRAM's /RAS low
  once with **two /CAS pulses** (page mode). The first fetches the **bitmap byte** (DLATCH); the second
  fetches the **attribute byte** (ALATCH).
- **The fetch rate** (078): this repeats twice per 16 pixels (8 T-states). LOAD moves the latched bitmap
  into the shift register every 8 pixels.
- **"Bit 7 is clocked out first"** (094).
- **The addresses** (094): the ULA puts its counter onto the DRAM address pins in three stages: the row,
  then the column for the bitmap, then the column for the attribute. Together they encode counter stages
  F-S. This is the hardware's own screen address arithmetic.
- **The attribute** (070, 094): bit 7 flash, bit 6 bright, bits 5-3 paper, bits 2-0 ink. With FLASH set, the
  flash flip-flop swaps ink and paper.

This matches the fetch model Vitrine (and ZXHawk, Fuse) already use: byte 1, attribute 1, byte 2 and
attribute 2, then shift.

### 3.4 Contention: how the ULA stops the CPU

The test description (094, "Testing ØCPU halting") states the rule in plain words. The 6C001 drawing has the
gate it describes: **INHIBIT Ø STOP**, fed by two flip-flops, **MREQ'** and **IORQ'**, which sample the bus
(017, 020).
- **The clock is held low.** In the active part of the field, with /MREQ high and an address in
  &4000-&7FFF (A14 = 1, A15 = 0), the CPU clock **only runs when counter bits D and E are both 0**. The
  rest of the time it is held **low**.
- **This gives the pattern.** D and E are both 0 for 2 of every 8 T-states, so a CPU arriving at the other
  6 waits until then: 6, 5, 4, 3, 2, 1, 0, 0.
- **The ULA samples the address before MREQ falls.** /MREQ must still be high: it decides at the start of
  the machine cycle, not during the access.
- **Outside &4000-&7FFF the clock runs regardless.**
- **I/O:** in the 5C102 test (094), taking /IORQ low with the clock stopped keeps it stopped until D and
  E are both 0. The 128's change request (034) describes the same "inhibit clock stopping gate" built from
  D and E.
- **No A0 term in the chip; the board adds it.** The I/O hold gate (nor61) takes /IORQ, the display window,
  the IORQ' latch, the CPU clock and NOR(D,E), and nothing else. A0 goes only to the port decodes: nor70
  clocks the border and MIC latches on OUT, and nor248 puts the keyboard and EAR on the data bus on IN. This
  was checked by eye on the scan (2026-10-16), not only in the netlist.
- **TR6 does the A0 gating.** The Issue 3 schematic (074) has TR6, a ZTX313 emitter follower: collector to
  +5 V, emitter to the ULA's /IORQ pin (33) at the ULA end of R27 (470R, in series from the CPU's /IORQ). A
  forum source puts its base on the Z80's A0 (pin 30); the sheet shows the base wire running to the CPU
  side. With A0 high, TR6 holds the ULA's /IORQ high, so the ULA never sees an odd-port cycle: no I/O
  contention and no port decode. This is the "spider" mod, which fixed the 5C112's over-contention, made
  part of the board because the ULA had no pin to spare (spectrumforeveryone.com, "ZX Spectrum ULA Types").
- **So the measured rule is right for Issue 3 and later boards**, and for Issue 2 boards with the spider mod:
  only even ports are contended at the ULA. Fuse (`spec48_port_from_ula`: every even port), ZXHawk and
  Vitrine all do this. MAME doesn't emulate contended I/O at all.
- **An Issue 2 board without the mod** contends every I/O cycle at the ULA, odd ports too. Vitrine models it
  as a non-default choice of the `board_issue` sync setting, "Issue 2, no spider mod" (2026-10-16).

### 3.5 Memory decoding and refresh

The test description (094, p7) gives the CPU-side decode:

| Inputs | Result |
|---|---|
| A14 = A15 = 0 | /ROMCS low. There is **no /MREQ term**: the 1981 design notes say this lets /ROMCS fall with M1 early, allowing 350 ns ROMs (070) |
| A14 = 1, A15 = 0, /MREQ low | /RAS and /CAS for the lower 16K, with /DRAMWE on writes |
| A14 = A15 = /MREQ = 0 | The ULA **tristates /RAS** |

The /RAS tristate is part of a board-level arrangement that Ferranti's 1983 reports describe in detail
(058, 059):
- **Lower 16K refresh:** resistor R57 joins the ULA's /RAS line to the Z80's /RFSH. The lower 16K is
  refreshed by the Z80's refresh cycles, through /RFSH pulling /RAS low while the ULA's /RAS output floats.
- **The R57 problem:** the step this left on the /RAS edge corrupted memory on some boards, and Sinclair had
  R57 left out on some issues.
- **The design notes** say the I register must not be &40-&7F (070). This is the origin of the Spectrum
  "snow" effect: with I in that range, the refresh address points into the lower DRAM, and refresh cycles
  disturb the ULA's fetches. See §3.9.

### 3.6 The ports

From the test description (094) and the block design (070):

| Access | ULA behaviour |
|---|---|
| IN, A0 low | The ULA drives **D0-D4 from KB0-KB4**, and **D6 from EAR**. Everything else stays tristate |
| OUT, A0 low | D0-D2 go to the **border latch**, D3 to **MIC**, D4 to the **speaker** |

- **The border latch clock** ("N.B LATCH CLK") is gated with the sampled **IORQ'** as well as /IORQ (017).
  Border changes are synchronised to the ULA's own sampling of the bus. That fits the 4-T-state border
  granularity Vitrine models.
- **The keyboard inputs** are sampled within about 500 ns of the scan line going low. Timex measured this
  when the Spectrum+ membrane's extra capacitance (about 100 pF, three times the old) caused ghost keys on
  low-threshold ULAs (039-042). It doesn't matter for emulation.

### 3.7 The shared MIC/speaker/EAR pin, and the Issue 2/3 EAR behaviour

- **One pin carries all three.** MIC out, speaker out and EAR in share a single pin (TAPE/LS). Its cell is
  drawn on 016, 076 and 109, and measured on 089 and 094.

| Port bit 4 (speaker) | Port bit 3 (MIC) | Pin voltage |
|---|---|---|
| 0 | 0 | below 0.3 V (5C102 cell, 089: 0.24 V) |
| 0 | 1 | 0.65-0.85 V (089: 0.74 V) |
| 1 | 1 | above 3.7 V (089: 4.0 V) |

The polarity labels on 089 and 094 disagree (/LS against bit 4), but the levels agree.

- **The EAR comparator** (094) reads **1 at 1 V on the pin and 0 at 0.5 V**. "These may be reversed,"
  the test notes add.
- **The comparator has hysteresis**, from a feedback resistor changed from 3.4K on the Mk1 to 4.4K (089).
- **What it means.** The MIC-only level (about 0.74 V) sits right at the EAR threshold, while the speaker
  level is far above it. Port &FE bit 6 therefore reads back the machine's own output: certainly when
  bit 4 is set, and marginally when only bit 3 is. Which level counts as high depends on the board's
  external network (Issue 2 against Issue 3 component values, see 056).
- **This is the electrical basis of the known Issue 2/Issue 3 difference.** Some software depends on it.

### 3.8 The colour outputs

The ULA makes **Y (inverted luma), U and V** with resistor DACs (016, 076, 109). Ferranti's probe-test
notes give the measured levels.

**Y** (089 p7). Black is 2.40 V and lower voltages are brighter:

| Colour | Y (V) | Below black |
|---|---|---|
| Blue | 2.25 | 0.15 |
| Red | 2.10 | 0.30 |
| Green | 1.79 | 0.61 |
| Bright white | 1.00 | 1.40 |
| Sync | about 4.1 | |

- The DAC weights are B 8K, R 4K, G 2K. Luma is therefore B : R : G ≈ 1 : 2 : 4.
- BRIGHT adds a further step through its own resistor pair.

**U and V** (094 p6): the deltas from black for each primary, for PAL even lines, in volts:

| | Black | Blue | Red | Green | Burst |
|---|---|---|---|---|---|
| U | 2.011 | -0.963 | +0.321 | +0.642 | 0.876 |
| V | 1.928 | -0.227 | +1.364 | -1.136 | +0.909 |

- On odd lines (K = 1) the V deltas change sign.
- Every colour is the sum of its primaries' deltas. The test notes compute magenta and white this way.

These give a **measured composite palette**: the Spectrum's colours as the ULA really encodes them, rather
than the conventional 0xD7/0xFF RGB values. (The Timex/Sinclair clamp-circuit correspondence (043) covers
the board-level U/V biasing.)

### 3.9 Snow

**What the drawing shows.** These parts of the 6C001's DRAM control are traced from the master drawing
(017), with `tools/schematic_trace` and by eye:

| Signal | Logic |
|---|---|
| **RASEXT**, a CPU access to the lower 16K | NOR(/MREQ, A15, NOT A14): high for any MREQ with A15 = 0 and A14 = 1 |
| **The /RAS pin** | NOR(RASEXT, RASINT), where RASINT is the ULA's own fetch timing, a decode of counter bits A–E. The pin goes low for either source, so a CPU access holds /RAS low whatever the ULA is doing |
| **The /RAS tristate** | The pin is a tristate buffer, enabled by NOR(/MREQ, A15, A14, a video term). It floats when the CPU addresses the ROM area outside the fetch window. That's how the Z80's /RFSH reaches the lower RAM through R57 (058, 059) |
| **ADSEL**, the DRAM row/column select | NOT RASINT. The address pins' enable (N.ADEN) is the inverse of ADEN |

**The timing**, from the 5C102 pixel-level diagram (077):
- **The fetch group:** the ULA stops the CPU's clock from two T-states before its first /RAS. So the four fetches (bitmap 1, attribute 1, bitmap 2, attribute 2) start two T-states into each 8-T-state contention group.
- **The pairs:** each pair is one /RAS with two /CAS. The ULA puts its row on the bus half a T-state before /RAS falls, and /RAS rises half a T-state before the second pair's /RAS.

**The mechanism.** The refresh half of an M1 (T3–T4) puts IR on the bus with /MREQ low. With I in
&40–&7F, RASEXT fires, and the NOR forces /RAS low:
- **On the bitmap-1 fetch:** /RAS falls before the ULA's row is on the bus, so the DRAM latches the refresh's row, R. Pair 1 then reads `(address & &FF80) | R`, and /RAS, still held, makes pair 2 repeat pair 1.
- **On the bitmap-2 fetch:** /RAS can't rise between the pairs, so the second pair is read with the first pair's row. Since a bitmap byte and its attribute share their low seven address bits (that's why they can share one /RAS), this is pair 1 again.

This matches Chris Smith's measurements of a real Issue 3 (zxdesign.info, "Dynamic RAM and Snow"). It also matches
Weiv's and MartianGirl's measured rules as ESPectrum implements them, which Vitrine follows.

**Vitrine** (2026-10-16) watches each M1's refresh from the Spectrum side; the shared Z80 is unchanged:
- **Models:** snow applies on the 16K, 48K, 128K and grey +2. On the 128 it also applies with I at &C0–&FF while a contended bank is paged at &C000. It is a display setting, "ULA snow", on by default.
- **Exact edges, still to confirm:** the exact half-T-state positions (the clock skew 073 mentions, and the gate delays of the 23.9.83 Mk7 mod) are still to be confirmed by simulating the traced netlist. The trace so far agrees with the published rules.

### 3.10 The traced netlist, running

The 6C001 master drawing (017) is traced into a netlist with `tools/schematic_trace`: 383 cells, and every net
that is read has exactly one driver. It is simulated with the cell macros of sheet 6C001/2. Run from the
oscillator alone, with the CPU bus idle, it reproduces the documented chip:

| Check | Netlist | Documents |
|---|---|---|
| Line | H-J divide by 7: 224 T-states | 070, 081, 094 |
| Frame | N-S divide by 39: 312 lines, 69,888 T-states | 070, 080 |
| /INT | Low 32 T-states, once a frame, at counter line 248 (decoded with the field-sync window, counter lines 248-251) | 080 |
| Video fetch | Per 8 T-states, two /RAS pulses each with two /CAS (bitmap then attribute) | 051, 073, 077 |
| Contention | With a contended address and /MREQ high, the CPU clock runs 2 T-states in 8 and is held low for 6 (6,5,4,3,2,1,0,0). It stops 2 T-states before the group's first /RAS | 077, 094 |

**The refresh, at gate level.** A Z80 bus model (`snowsim.py`, `snowsweep.py`) drives the netlist with NOPs from
uncontended memory and I=&40. The refresh's /MREQ, with IR in &4000-&7FFF, does drive /RAS through
RASEXT, as §3.9 says. Two further results come out of the simulation:
- **IR contention at T1.** At the rising clock edge that starts the next M1, the Z80 has not yet replaced IR on
  the bus (its address delay is about 110 ns), so the ULA samples a contended address with /MREQ high and stops
  the clock once. After that, 4-T-state instruction streams lock their refresh to two phases of the 8-T-state
  group.
- **No corruption in the locked phases.** In one, /RAS falls 3/8 T-state early while the ULA already drives its
  row. In the other, the refresh only stretches /RAS after the second pair.

Both depend on analogue timing that a unit-delay simulation can't settle: the ULA's sampling point against
the Z80's output delays. Real snow (irregular, measured by Chris Smith on an Issue 3) shows the refresh does
reach the fetch in practice. **Open:** compare the IR contention at T1 with measurements on real hardware
before modelling it in Vitrine. Vitrine's snow follows the published measured rules (§3.9).

### 3.11 Ferranti's production test, replayed on the netlist

Ferranti tested every 6C001 on a Membrain tester. The archive keeps two of its programs:
- 092: the package test, issue 2, 27 June 1983;
- 091: the earlier part-probe test.

Both are listings of the tester's own language. `tools/schematic_trace/membrain.py` replays such a listing
against the traced netlist, step by step, and reports every compare that disagrees. This is the strongest
check of the trace there is: it is silicon's own behaviour, written down cycle by cycle in 1983.

**The language** (decoded from the listings; the header gives the pin map):

| Statement | Meaning |
|---|---|
| `H<pins>`, `L<pins>` | Drive a chip input high or low, or set the level expected on a chip output |
| `I<pins>`, `O<pins>` | The tester drives these pins (chip inputs), or reads them (chip outputs). `I*`: all driven |
| `M<pins>`, `N<pins>`, `N*` | Include pins in the compare, leave them out, compare nothing |
| `X` | Compare every included pin |
| `C(n)+42` | n pulses on channel 42: the buffer card's clock into the oscillator pin (39, disconnected from the tester) |
| `C(n)-3` | n negative pulses on pin 3 (/RD) |
| `GP(n)` | Compare, and if every pin agrees, jump to step n. Used to search for a counter state |
| `R(n)[...]`, `D(n)`, `B(n)`, `T(n)` | Repeat; strobe delay; fail bin; step label |
| Channel 41 | The buffer card's pull on floating pins: low pulls up, high pulls down. /RAS and A0-A6 are tristate |
| Channels 44-68 | Buffer-card comparators on the analogue outputs: sync (45), luminance (58), the Y levels (59-68), tape (51-53) |

**What the listing tests, in order:**
1. The bus and decodes: /ROMCS = A14 OR A15; /CAS, /DRAMWE and /RAS for CPU accesses; the keyboard data path.
2. **The counter**, through a test mode: with /MREQ and /IORQ both low (impossible on a Z80) and /RD high,
   /WR low, KB0 becomes an output carrying the top counter bit, and A14 = A15 = 1 splits the counter. The
   program searches (`GP`) for its edge, then checks that it stays high for exactly 229,376 oscillator cycles
   and low for 50,176.
3. /INT: low at count 222,208, high 128 cycles later.
4. **CPU clock halting**: memory contention (A14 high, /MREQ high) and I/O contention (/IORQ low), one
   oscillator cycle at a time.
5. **The DRAM addresses**: the row and both column addresses of each fetch, the /RAS and /CAS edges, and
   that A0-A6 float between fetches. Fourteen row reads follow, each at a count where one more row bit
   changes.
6. Video: sync width, the pixel shift register (the tester supplies the screen bytes on D0-D7), the border,
   EAR and MIC, blanking, the Y levels and FLASH. The FLASH test uses the second test mode (/MREQ, /IORQ and
   /RD low, /WR high): each /RD pulse then clocks the line counter, 2,184 pulses a frame.

**Tracing errors the vectors found**, now corrected in `6c001-1_manual.json`:
- **/ROMCS** was joined to the /DRAMWE logic by an earlier manual wire. It is NOR(A14, A15) inverted.
- **The test-mode detectors** (nor63, nor64) read N.VIDACC instead of /RD and /WR, through a pencil stroke
  in a hand-written "WR" note and a T-join at a corner.
- **CASINT1's third input** was joined to the OSC/2 net at a crossing with no dot. It is counter cell C.
- **D4's output driver** and **an input of the BURST gate** had broken wires.
- **A2's row address bit.** The drawing, at issues 2 (020) and 3 (017), takes it from cell F's NQ: the same
  bit as A1, inverted. That would scramble every other pair of screen columns. Silicon takes it from cell G,
  as the row reads require. This is the one correction made **against** the drawing, on the vectors'
  evidence. The same vertical also feeds inv108 (the counter enable logic); the counter tests pass with the
  change.

**Results**, with the tester model below: 8,953 compares, 77 disagreeing.

| Section | Compares | Disagree | Note |
|---|---|---|---|
| Bus and decodes | 14 | 0 | |
| Counter (test mode) | 12, plus the searches | 0 | Exact to the oscillator cycle |
| Keyboard | 8 | 4 | The harness: see below |
| /INT | 8 | 0 | |
| CPU read and write | 16 | 4 | The harness: see below |
| **CPU halting** | 47 | 0 | Memory and I/O contention, cycle by cycle |
| DRAM address reads | 219 | 10 | Every row bit right; a few edges one cycle early |
| Sync | 70 | 2 | The width is exact (64 cycles); the pulse is one cycle early |
| Pixel shift register | 64 | 22 | Depends on when the attribute and bitmap are latched |
| Border | 28 | 15 | As above |
| EAR/MIC | 5 | 1 | Needs the buffer card's analogue tape drive |
| Blanking | 662 | 1 | |
| FLASH | 35 | 18 | The flash divider counts correctly; FLASH never reaches the output, as the attribute latch misses its bit |

Lost: steps 328-352 (the U and V levels) are on a fanfold page that lies under another in the photograph.

**What the remaining disagreements are.** Nearly all are the same thing: the video fetch is one oscillator
cycle (35 ns) earlier in the simulation than on silicon. The column address switches, the second /RAS falls
and sync starts one cycle early, and the tester's screen bytes are then latched at the wrong moment. These
are the paths Ferranti tuned with deliberate delays: the six small inverters on /CAS, the four-inverter
chain that stretches /RAS, and the Mk7's extra gates on ADSEL and /CAS (018). A unit-delay simulation can't
place them in absolute time.

**The tester model** that fits best:
- The oscillator pin is low for the first half of each tester cycle and high for the second.
- The tester strobes the outputs 4-20 gate delays after the oscillator rises. Results are the same anywhere in
  that range, and later strobes do worse.
- Gates are inertial: a pulse shorter than a gate delay is swallowed. Without this, a ripple glitch on
  NOR(D,E) opens the IORQ' latch and the I/O contention never happens.
- The six small inverters on /CAS each take about six gate delays.

With this model, a static compare that follows a burst (keyboard T113-T116, read/write T136-T139) disagrees.
A strobe that matches the listing straight after a burst becomes wrong once the logic settles, so these
steps can't all fit one unit-delay model. Again, this is a matter of absolute delays.

**Findings for the chip:**
- **The test modes** are as the 1982 description (094) says. The second one clocks the line counter from
  /RD, 2,184 pulses a frame.
- **Memory contention** is confirmed edge by edge: the clock stops, and restarts, on a CPU clock edge, as the
  MREQ' latch samples the bus.
- **I/O contention** holds the clock while /IORQ is low, until counter bits D and E are both 0 (gate nor61,
  with the IORQ' latch).
- **No A0 term in the chip:** nor61 and the IORQ' latch have no A0 input. The board adds it: TR6 holds the
  ULA's /IORQ high when A0 is high (§3.4).

## 4. The Spectrum 128 ULA (7K010)

- **What it is** (028, 086): a "customised CML array, video display generator" in a **48-pin** package.
  - Its clock is **17.7345 MHz**, five times the 3.5469 MHz CPU clock.
  - It outputs digital **RED, GREEN, BLUE, BRIGHT and /SYNC** for a TEA2000 PAL encoder (021, 027), and an
    8.86 MHz differential pair.
- **The pinout** (030, 032): Ferranti's confirmed pinning for "Project Derby", 14 June 1985. Among the pins
  are **VB**, the video bank select from the paging latch, and **C**.
- **The screen bank is a DRAM address bit.** Sinclair's change request for the -5 (034) says **VB is output
  on A7 during CAS**, so the 128's choice of screen (bank 5 or 7) selects a column address bit of the video
  DRAM.
- **Refresh:** the same request moves refresh counter bit P from A0 during CAS to **A7 during RAS**. This
  makes refresh 8-bit and allows a wider choice of RAM chips.
- **Contention is gated by the same D and E bits as the 48K's.** The request asks for more overlap
  between them "at the inhibit clock stopping gate", to remove a glitch on the clock at high temperature.
- **The audio pin** (085): the 7K010's EAR input has explicit hysteresis, and /MIC/LS is a three-level
  output, as on the 48K ULA.
- **The frame** (022): unlike the 6C001's chain of single flip-flops, the 7K010 draws its counters as
  blocks: a **÷456** pixel counter ("MOD 2", 456 pixels = **228 T-states per line**) and a **÷311** line
  counter ("MOD 3"). 228 x 311 = **70908 T-states**, exactly the 128's frame as Vitrine (and Fuse) have it.
  Its N.INT, N.BLANK, N.SYNC, N.FIELD and VIDEN are NOR decodes of those counters, as on the 48K.
- **Not traced:** which counter bits feed the 7K010's N.INT, which would give its length. Vitrine's 36
  T-states comes from Fuse's measurements of real machines, so a trace would confirm rather than correct it.

## 5. The board around the ULA

- **The board schematics:** Issue 2 (068, 071), Issue 3 (074), Issue 6A with the ZX8401 (069), and the 128
  (023, 026).
- **The ZX8401** (046) is Sinclair's chip for the Issue 6 boards. It replaced the TTL that multiplexes the
  upper 32K's addresses and makes its DRAM timing.
- **The 1984 memory-timing memo** (044) explains why the second-source gate arrays (Texas, Signetics,
  Norsem) behaved differently: their delays differed by up to 30 ns. The 6A board's optional 74LS04 delay
  links are for this.
- **The 470R resistors** isolate the ULA's data and address bus from the CPU's on every issue. This is
  the hardware behind the floating bus: with nothing else driving the CPU's bus, an IN from an unattached
  port sees the ULA's video fetch through them.

## 6. Other machines and peripherals

For when Vitrine grows beyond the Spectrum and CPC:

| Hardware | Documents | What's there |
|---|---|---|
| **ZX81 / TS1000** | 105, 011, 102, 103, 104, 096, 139, 137 | Full gate-level logic of the 2C158, 2C184 and 2C210, with cell circuits. Timex's TS1000 specification: the USA/UK pin is read with the keyboard to choose 50/60 Hz, and "frame sync is produced by uP and software, not ULA". The 3-level video and tape cells with levels (white 4 V, black 2.8-3 V, sync 0 V). A memory-decode map. The rear connector |
| **ZX Printer** | 106, 117, 010, 116, 012 | The 1026 ULA's complete logic and I/O cells (port decode on A2, /IORQ, /RD, /WR; D0-D2 in; D6, D7 out; encoder, paper, motor, brake, stylus) and the printer's circuit |
| **Interface 2** | 115 | ULA 1050: two groups of five inputs, selected by A11 or A12, read on D0-D4 with /IORQ, /RD and A0 low. Exactly how Interface 2's joysticks appear as keys 1-5 and 6-0 |
| **Interface 1 and Microdrive** | 001-009b | The Microdrive ULA (2G007) at transistor level with its COMMS daisy chain, and the Microdrive and Interface 1 schematics with the ROM-paging decode (74LS260) and the gate array's pins |
| **Kempston disc interface** | 099, 100 | A WD1770 interface with its port decoding written on the sheet |
| **TS2068 planning** | 049, 054 | Timex's requests for a 48-pin ULA (push-pull speaker, VCC2 inside, a chroma-bias pin) and Ferranti's options |
| **ZX81 RAM packs and a Spectrum 32K board** | 140, 141, 072 | DRAM designs |

## 7. Vitrine against the documents

| Item | The documents | Vitrine now | Action |
|---|---|---|---|
| T-states per line, lines, frame (48K) | 224, 312, 69888 (070, 081, 094) | The same | None |
| Display window | Counter lines 0-191; first 128 T-states of each line (094) | `first_paper_line` 64 after the interrupt, 128-T window | None |
| Interrupt length (48K) | One H step = 32 T-states, 9.14 µs (080) | `interrupt_length` 32 | None |
| Interrupt to display | 64 lines = 14336 T-states, same horizontal phase (080) | The same | None |
| FLASH | /32 counter: 32-frame cycle, toggling every 16 frames (070) | Toggles every 16 frames | None |
| Fetch order | Bitmap then attribute per /RAS, twice per 8 T-states (051, 073, 077) | The same render table | None |
| Contention pattern | Clock held while D or E is high: 6,5,4,3,2,1,0,0 (094, 017) | The same | None |
| Contention sampling | Address sampled with /MREQ still high (094) | Address-based contention per machine cycle | None. A gate-level trace would pin the exact T-state offset |
| I/O contention and A0 | 5C102 test contends on /IORQ; A0's role unconfirmed (§3.4) | Even ports contended at the ULA; odd ports only if the high byte is &40-&7F | Trace the 6C001 net (§8) |
| **EAR reads back MIC/speaker (Issue 2/3)** | Shared pin; levels and EAR threshold measured (089, 094) | Issue 3 only: with no tape playing, bit 4 of the last OUT is read back (as ZXHawk) | **Done** (2026-10-15): the `board_issue` sync setting gives the 16K/48K an Issue 2 board, where bit 3 counts too |
| **Snow** | /RAS = NOR(RASEXT, RASINT); a refresh with I in &40-&7F holds or drops /RAS (017, 077, §3.9) | Not modelled | **Done** (2026-10-16): the published rules (Smith; Weiv and MartianGirl via ESPectrum), confirmed so far by the trace |
| **Colours** | Measured Y/U/V levels (089, 094) | Conventional RGB (0xD7/0xFF) | Optional: a "measured (composite)" palette derived from the levels |
| 128 frame | ÷456 pixel and ÷311 line counters: 228 x 311 = 70908 T-states (022) | The same | None |
| 128 interrupt length, contention | 7K010 logic (022); D/E clock-stop gate (034) | 36 T-states (measured, Fuse), 48K pattern | Optional: trace 022's N.INT (§8) |
| Floating bus | 470R isolation; ULA fetches visible (069, 071) | Reads the fetch in progress | None |

Nothing found so far contradicts Vitrine's timing model. The ZXHawk/Fuse values it inherited agree with the
chip's own design. There were two gaps: the Issue 2 EAR read-back and snow, both now done. There is one optional
improvement, the measured palette.

## 8. Follow-up work

1. **Issue 2/3 EAR feedback.** Done 2026-10-15. Vitrine already read back bit 4 (Issue 3), as ZXHawk does.
   The `board_issue` sync setting now gives the 16K/48K an Issue 2 board, where MIC alone (bit 3) also
   reads high. The Spectrum FAQ's measured table agrees with Ferranti's levels.
2. **A gate-level trace of the 6C001 (017).** The drawing is clean enough to turn into a netlist: counter
   flip-flops A-X, the CPU interface latches, the decodes, the address multiplexer and the colour logic.
   Simulated, it would be ground truth for:
   - the exact T-state offsets of contention, the interrupt and the border latch;
   - the I/O contention's A0 term;
   - the snow mechanism.

   A large but well-defined job. The photos need careful net-following across tiles, and other people
   will be doing the same with this release.
3. **The Membrain test vectors (091, 092).** Done 2026-10-16 (§3.11). The package test is decoded and
   replayed on the netlist. It found six tracing errors and one drawing error (A2's row bit). The functional
   tests pass. The rest disagree by one oscillator cycle on the delay-tuned fetch paths. The chip has no A0
   term in I/O contention: on Issue 3 boards, TR6 supplies it (§3.4).
4. **The 7K010 (022).** Its frame (228 x 311) is confirmed. Tracing its N.INT inputs would confirm the
   36 T-state interrupt that Fuse measured.
5. **Snow.** Done, from the published rules. Simulating the traced netlist (item 2) will confirm the
   half-T-state edges.
6. **A measured palette**, from §3.8: convert Y/U/V to RGB with the standard PAL matrix, normalise, and
   offer it beside the conventional palette.
7. **Future cores and devices:** the ZX81 (§6) has its complete ULA logic here, and so do the ZX Printer
   and Interface 2.
