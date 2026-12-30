# The BBC Micro: research and implementation plan

Status: **built, 2026-10-18 on** (§11 tracks what is done and what is still open; §1-§8 are the plan as written
before the build, so their "In Vitrine" column is that day's). Planned 2026-10-17. The user plans a BBC Micro core covering
the **Model A, Model B and the Master**, done "the same as the SAM": our own core, other emulators as
references, accuracy first.

References and media are kept local under `tests/data/local/bbc/` (gitignored). Nothing there is
committed.

## 1. Summary

| Need | In Vitrine | Work |
|---|---|---|
| 6502A at 2 MHz (A, B, B+); 65C12 (Master) | — (planned: [research/6502.md](research/6502.md)) | The shared `M6502<Link>`, with a 65C12 variant |
| The 1 MHz bus: SHEILA accesses stretch the CPU | — | In the machine's `Link` |
| 6845 CRTC | — (the CPC will need one too) | A shared device, `devices/video/mc6845/`, with types. **CPCHawk's CRTC is the user's own work**: port it for the CPC and the BBC |
| Video ULA: modes 0-6, palette, flash, cursor | — | New, in the core |
| SAA5050 teletext (mode 7) | — | A new device with character rounding, double height, held graphics |
| SN76489A sound at 4 MHz | — | A new device at the AY's standard (band-limited), from the datasheets and MAME's notes on the variants |
| Two 6522 VIAs (system, user) | — | A new shared device (the VIC-20 and the 1541 use it too) |
| Keyboard (10 × 8 matrix, auto-scan) and BREAK | — | In the core |
| Cassette through the 6850 ACIA and Serial ULA | Tape deck, CSW, WAV | The UEF format; the Serial ULA's FSK (1200/2400 Hz) |
| Intel 8271 (Model B DFS) | — | A new controller. Chris Evans's 8271 work (beebjit) is the reference |
| WD1770/1772 (B+, Master; Opus, Watford) | **The +D's WD1772 (uncommitted, S0 of the SAM plan)** | Add the 1770's differences (step rates, spin-up) |
| **FM encoding** (single density: DFS discs, the 8271) | MFM only | **Add FM to the floppy layer.** The main shared gap |
| Disc images: SSD, DSD, ADF/ADL, FSD, HFE | EDSK, flux formats (HFE, SCP, IPF...) | SSD/DSD/ADx readers; **FSD** (protected discs) |
| uPD7002 ADC (analogue joysticks) | — | Small, in the core |
| MC146818 RTC/CMOS (Master) | — | A small device (the SAM's Dallas clock is related) |

**Recommendation.** Build the shared devices first, each with its own tests:
- the 6502 family (from the 6502 research);
- the 6522 VIA;
- the 6845 CRTC (with the CPC in mind);
- the SN76489;
- FM in the floppy layer.

Then the Model B with tape (the most software), then discs (8271, then 1770), the Master, and the
peripherals. §8 has the phases.

## 2. The machines

| Model | Year | CPU | RAM | Video | Disc | Notes |
|---|---|---|---|---|---|---|
| Model A | 1981 | 6502A, 2 MHz | 16K | Modes 0-7 (the high-memory modes need 32K) | None as standard | Many sockets left empty (no user VIA, ADC, serial) |
| Model B | 1981 | 6502A, 2 MHz | 32K | Modes 0-7 | 8271 + Acorn DFS (upgrade); Watford/Opus 1770 boards common | The main model: most software |
| Model B+ (64/128) | 1985 | 6502A, 2 MHz | 64K (20K shadow screen + 12K), 128K version | As B, with shadow modes | WD1770 | Its own MOS (B+MOS) |
| Master 128 | 1986 | 65C12, 2 MHz | 128K: main 32K, shadow 20K, ANDY 4K, HAZEL 8K, 4 × 16K sideways RAM | As B, shadow | WD1770 (ADFS and DFS) | MOS 3.20/3.50; CMOS RTC; two cartridge slots |
| Master Compact | 1986 | 65C12 | 128K | As Master | 1772, 3.5" | Digital joystick; no 8271 or user ports. Optional |
| Olivetti Prodest PC 128 S | 1987 | 65C12 | 128K | As Master | 1772, 3.5" | The Master Compact as sold in Italy, with its own MOS |
| (Master ET, Turbo, 512) | | | | | | Variants of the Master: later, if at all |

**Defaults:** the Model B with OS 1.20 and BASIC II (most software); the Master 128 with MOS 3.20.

**Second processors (the Tube):** 6502, Z80, 80186, 32016, ARM eval. Each is a whole machine on the
far side of a FIFO. Out of scope at first, with the 6502 second processor (Elite's) as a later
candidate.

## 3. The hardware

Sources:
- the BBC Microcomputer Advanced User Guide and Service Manual;
- MAME's `acorn/bbcb.cpp` and `bbcm.cpp` (BSD-3-Clause; read, local in `tests/data/local/bbc/ref`);
- b2's and beebjit's documentation and source (GPL-3.0, compatible);
- the stardot.org.uk community's measurements.

### 3.1 Clocks, memory and timing

- **One 16 MHz crystal:** CPU 2 MHz, CRTC 2 MHz (1 MHz in the 20-column modes), VIAs 1 MHz,
  SN76489 4 MHz.
- **RAM runs at 4 MHz,** shared in alternate halves by the CPU and the video: no contention.
- **The 1 MHz bus:** SHEILA (&FE00-&FEFF), FRED (&FC) and JIM (&FD) are 1 MHz devices.
  - An access to them stretches the CPU's cycle to line up with the 1 MHz clock: one or two extra
    2 MHz cycles. Which addresses stretch differs by model.
  - Exact stretching is timing-critical. Demos and protection depend on it.
- **Sideways ROM/RAM:** 16 banks at &8000-&BFFF, chosen through ROMSEL (&FE30). The Master's ACCCON
  (&FE34) selects shadow, ANDY and HAZEL.

### 3.2 Video

- **The 6845 CRTC** makes the timing (programmable): normally 64 µs lines, 312 lines, 50 Hz,
  interlace by register. Hardware scrolling is the CRTC's start address. A screen wraps by the
  addressable latch's C0/C1 bits (&3000-&7FFF sizes).
- **The Video ULA** (&FE20 control, &FE21 palette):
  - modes 0-6 at 1, 2 or 4 bits a pixel;
  - 16 logical colours onto 8 physical, with hardware flash;
  - the cursor (its width from control bits);
  - the teletext select.
- **Mode 7:** the CRTC fetches bytes to the **SAA5050**, which draws teletext:
  - control codes, alphanumeric and graphics sets (contiguous and separated), held graphics;
  - double height, flash, conceal;
  - **character rounding**: the 5 × 9 font smoothed to 10 × 18 by diagonal fill, as the chip does.
  - The font is in the chip. It must be built from the datasheet's character table: a dump of the
    chip's ROM is Philips' data.
- The framebuffer must take mode 0's 640 pixels and mode 7's 480 with rounding, and interlace (mode
  7's 18-line characters are interlaced on the real machine).

### 3.3 Sound

- **SN76489A** at 4 MHz (MAME: `SN76489A(16_MHz_XTAL / 4)`): three square-wave channels and noise,
  4-bit attenuation in 2 dB steps.
- It is written through the system VIA's port A, latched by the addressable latch's sound-enable bit
  (with the chip's write cycle time).
- **The variant matters:** the noise LFSR's taps and output bit differ between the SN76489,
  SN76489A, SN76496 and the Sega chips (MAME's notes, Lord Nightmare's and Michael Zapf's tests).
  Take the BBC's from measurement (b2, beebjit and the stardot threads).
- **Build it at the AY/SAA standard:** edges stepped exactly, band-limited steps into the
  StereoSynth, per-channel gain and mute.
- **Speech (optional, Model B):** TMS5220 + TMS6100 (MAME's tms5220, BSD-3, after Lord Nightmare's
  decap). Later.

### 3.4 The VIAs, keyboard and ports

- **System VIA (&FE40):**
  - port A: the keyboard and the sound data;
  - port B: the addressable latch (IC32: sound and speech enables, keyboard auto-scan, the screen
    wrap C0/C1, caps and shift lock LEDs), joystick fire buttons, speech;
  - CA1: vsync (the frame interrupt); CA2: keyboard; CB1: the ADC's end of conversion; CB2: light
    pen.
- **User VIA (&FE60):** the printer (Centronics on port A, CA1/CA2) and the user port (port B,
  CB1/CB2).
- **The keyboard:** 10 columns × 8 rows. With auto-scan on, the keyboard's own counter scans and
  raises CA2 on a key.
  - The startup links (8 DIP switches: the default mode, disc options) are read through row 0.
  - **BREAK is hard-wired to reset** (with CTRL/SHIFT, a hard break or the boot).
  - Ten red function keys f0-f9.
- **The 6522 timers** are central to BBC timing (the MOS's 100 Hz clock, music, demos). Their exact
  behaviour (latch reload one cycle late, PB7 output, the one-shot quirks) must be right. A shared
  device with its own tests: Tom Seddon's VIA tests run in b2.

### 3.5 Storage

- **Cassette:** the Serial ULA (&FE10) and a 6850 ACIA (&FE08).
  - 1200 baud (or 300) FSK: a 1 is two cycles of 2400 Hz, a 0 one cycle of 1200 Hz.
  - Motor relay.
  - **UEF** (the standard BBC tape image: gzipped chunks of data, tones, gaps and baud changes) and
    CSW.
  - Vitrine's tape deck carries pulses: UEF becomes pulses. The ULA decodes them back into bits for
    the ACIA.
- **Intel 8271 (Model B):** a microcoded controller with its own command set. FM only, normally.
  - Acorn DFS: 40 or 80 tracks, 10 sectors of 256 bytes, FM.
  - Chris Evans decapped and reverse-engineered the 8271 for beebjit. That is the accuracy reference.
- **WD1770/1772 (B+, Master, Opus, Watford, Solidisk):** FM and MFM. The Master's ADFS is MFM, 16
  sectors of 256 bytes. **Vitrine's WD1772 (from the +D work) covers most of it.**
- **FM is the new piece:** Vitrine's flux tracks are MFM cells today. FM needs its own encoding (4 µs
  cells, clock bit every cell, its own marks: FE/FB with C7 clock) in `mfm_format` and the
  controllers. The SAM and Spectrum need none of it. The CPC (rarely) and the BBC do.
- **Images:**
  - SSD and DSD: DFS sector dumps, single and double sided;
  - ADF, ADL, ADM: ADFS dumps;
  - **FSD**: protected discs, per-sector IDs, sizes and errors, from bill carr's tools;
  - HFE, SCP: flux, already in Vitrine;
  - MMB: an SD card of discs, for MMFS. Later.

### 3.6 The rest

- **uPD7002 ADC** (&FEC0): four channels, the analogue joysticks. End of conversion on the system
  VIA's CB1.
- **Econet** (MC68B54 ADLC): out of scope.
- **The 1 MHz bus and the Tube:** out at first.
- **The Master:**
  - MC146818 RTC with 50 bytes of CMOS RAM: settings live there, so it must be saved and seeded
    deterministically, as the SAM's clocks are;
  - the cartridge slots;
  - the 65C12.

## 4. ROMs (decision needed)

The machine needs Acorn's:
- MOS (OS 1.20 for the A/B, B+MOS, MOS 3.20/3.50 for the Master);
- BASIC II (and BASIC IV in the Master);
- DFS 0.90 or 2.26, ADFS;
- the 1770 DFS for the B+.

**The position isn't clear-cut:**
- **Against shipping:** while Acorn existed it did not permit the ROMs' use outside Acorn hardware,
  and older archives removed them at its request (bbc.nvg.org's FAQ).
- **For:** today b2 (`etc/roms`: OS12.ROM, BASIC2.ROM, B+MOS, the Master sets, DFS, Opus and Watford
  ROMs, "freely available and distributable") and jsbeeb ship them, and BeebEm ships a MOS 3.50
  set.
- **Unknown:** who holds Acorn's 8-bit ROM copyrights now. No source found settles it.

**Proposal: local-only to start** (like the Pentagon and TR-DOS ROMs), resolved by SHA-1 through the
firmware manager, with the decision left to the user, as for the SAM's ROM 3.1. **Open question 1.**

## 5. What other emulators ship

| | b2 (Tom Seddon) | beebjit (Chris Evans) | jsbeeb (Matt Godbolt) | B-Em (Tom Walker, stardot) | BeebEm | MAME |
|---|---|---|---|---|---|---|
| Licence | GPL-3.0 (`src`) | GPL-3.0 | GPL-3.0 | GPL-2.0 (check each file for "or later") | Check | BSD-3 (`bbcb.cpp`) |
| Models | B, B+, Master 128, Master Compact (Olivetti PC 128 S) | B, Master | B, Master | A, B, B+, Master, Compact | B, B+, Master 128, 65C02 | All, and many add-ons |
| Accuracy | High: half-cycle 6502 and VIA timing, its own test suite (`etc/b2_tests`), Lorenz, Dormann, cmos_adc_sbc, teletest | High: an 8271 from its decap, the 1770, FSD protected discs, fast (a JIT) | High: the 6502 and VIA timing, integration tests (with beebjit's) | Good: many second processors, music 5000, IDE | Older | Broad; add-ons (Econet, speech, music) |
| Notable | A debugger, save states, video recording | Protected discs; CLI | Runs in a browser; bbcmicro.co.uk uses it | Tube processors | | Every peripheral |

**References for each part:**
- **6502 and VIA:** b2 and beebjit, with their test programs as the proof.
- **8271:** beebjit.
- **SAA5050 rendering:** b2 and jsbeeb.
- **The 1 MHz stretch:** b2.

All GPL-3.0 except MAME (BSD-3) and B-Em (GPL-2.0): compatible as references; port from any of them
with notices.

## 6. Test suites

b2's `etc` has most, in one place:
- `6502_65C02_functional_tests` (Klaus Dormann);
- `cmos_adc_sbc` (65C12 decimal);
- `testsuite-2.15` (Lorenz's 6502 suite);
- `teletest_v1` (teletext);
- `b2_tests` (its own, VIA timing among them);
- `taliadon_test`.

Also:
- Tom Harte's SingleStepTests for the 6502 and 65C12;
- beebjit's and jsbeeb's integration tests;
- Kevin Edwards' protection tests (protected discs);
- the stardot "beeb test" discs.

Each device gets its unit tests from these before the machine depends on it, as the SAM's SAA did
against SAASound.

## 7. Software and images

- **TOSEC on archive.org:** "Acorn BBC Micro Complete Set [TOSEC 12-31-2021]"
  (`acorn-bbc-micro-complete-set-tosec`) and "Acorn BBC (2012-04-23)".
- **bbcmicro.co.uk:** the complete games archive (jsbeeb's), for reference.
- Fetched only as needed, kept local, never committed (the standing rule).

**Photographs (Wikimedia Commons), for the model picker:**

| File | Author | Licence | Use |
|---|---|---|---|
| BBC Micro Front Restored.jpg (1024 × 730) | Stuart Brady; restored by Ubcu | Public domain | Model B (and A, B+: the same case) |
| Acorn BBC Micro.jpg (5195 × 3463) | simon.inns | CC BY 2.0 | Alternative B |
| Acorn BBC Master Series.jpg | (see Commons) | CC BY-SA 2.0 | Master 128 |
| Acorn 8-bit microcomputers (cropped) BBC Master AIV.jpg | Simon Inns | CC BY 2.0 | The Master AIV (Domesday) |
| BBC Master Compact (Beeb at 30 event).jpg | Sam Radmall | CC BY-SA 2.0 | Master Compact |
| BBC Micro keyboard.jpg; BBC Micro Type 1.jpg | Daniel Beardsmore | Public domain | Keyboard layout reference for the on-screen keyboard |
| BBC Micro Model B rear ports.jpg | Barney Livingston | CC BY-SA 2.0 | Docs |

**Monitor bezel:** the BBC was sold with Microvitec Cub monitors (the classic school setup) and used
with TVs. A **Microvitec Cub** bezel, procedural, VITRINE on its badge, is the natural pick. To
confirm with the user and their reference photos.

## 8. Phases

### B0. Shared devices, each with its own tests
- `M6502<Link>` with a 65C12 variant ([research/6502.md](research/6502.md)): Harte's tests, Dormann,
  perfect6502.
- The 6522 VIA: the timer quirks, shift register, port latching. Tom Seddon's VIA tests.
- The 6845 CRTC, typed (port CPCHawk's: the user's own). The CPC shares it.
- The SN76489 family, its variants as types. Compared with MAME's model and measured BBC captures.
- FM encoding in the floppy layer.

### B1. Model B, tape
- Memory, sideways ROM paging, the 1 MHz stretch.
- The Video ULA and modes 0-6; the SAA5050 and mode 7 (with rounding).
- The keyboard with auto-scan, BREAK; the system VIA.
- SN76489 sound.
- The Serial ULA, the ACIA, UEF/CSW tapes.
- **Exit:** BASIC's prompt, a tape game, the determinism test, b2's 6502 and VIA tests passing.

### B2. Discs
- 8271 + DFS (SSD/DSD).
- WD1770 (Watford and Opus DFS, the B+).
- FSD (protected).
- The disc panel and catalogue (DFS and ADFS) in `disk-info`.

### B3. The Model A and B+, then the Master 128
- 65C12, ACCCON, shadow RAM, ANDY and HAZEL, the RTC/CMOS, MOS 3.20, ADFS, the cartridges.

### B4. Frontend
- Model photographs.
- The BBC keyboard on screen (its own shape, the red function keys).
- The Cub bezel.
- The core menu: the startup links and the ROM slots.

### B5. Peripherals
- uPD7002 joysticks, ~~the printer to a file~~, speech (TMS5220).
- Music 500/5000 and the 6502 second processor.

### B6. Jukebox
- The SN76489 can be logged as **VGM** (it has the chip). The ripper's watch-and-capture approach
  carries over.

## 9. Decisions (the user, 2026-10-17)

1. **The Acorn ROMs are local only** (gitignored, `tests/data/local/firmware/bbc/`). As with the
   other local firmware, they are copied into every build folder's `userdata/firmware` for testing.
2. **Models:** the Model B and Master 128 first, then the A and B+. The Master Compact is in too.
3. **The bezel is a Microvitec Cub.** See §10 for the reference and its own screen model.
4. **Order:**
   - build the 6502 once, with the 6510 and 65C12 variants, before the C64 or the BBC;
   - **port the CPC core before work on the BBC begins**;
   - the 6845 comes from AIHawk's CPC CRTC (§10).

## 10. The CRTC and the Cub's screen (from AIHawk; a snapshot of 2026-10-17)

**The user is still finishing AIHawk's CPC CRTC and its screen/monitor model** (read 2026-10-17,
read-only; the newest commits are CRTC 2 and the monitor's sync handling):
- the CRTC as types: `CRTC.Type0`, `Type1`, `Type1B`, `Type2`, `Type3`, `Type4`, sharing
  `CRTC.Engine`;
- a separate `Screen.cs`, the monitor: how it follows the syncs.

**Its state on 2026-10-17** (from AIHawk's agent, via the user):
- **CRTC 0 itself:** one open item, Shaker A7 (block A/B after R13 = 4: the photograph shows the grid
  on every eighth line). AIHawk follows ACCC 13.8.3 and agrees with CPC Syntax Error; no mechanism
  for the photograph is known.
- **Everything else open on CRTC 0-2 is the monitor model:**
  - D4 settles 9 pixels short;
  - D8's unsynced rows don't drift;
  - crtc_r6's 344-line frame rolls.
- **Still to come:** modules C and D on CRTC 0 not yet compared with CPC Syntax Error.
- **The user:** porting the CPC to Vitrine can start now, with AIHawk's later fixes brought across.

**Pull it in with the CPC port** (fixes from AIHawk forwarded after), as the shared `devices/video/mc6845/` (types as
template parameters or a type field), with the screen model beside it. The CPC uses both.

**The BBC's CRTC is Hitachi's HD6845S** (MAME's `HD6845S(16_MHz_XTAL / 8)`): type 0 in the CPC's
numbering.

**The Cub needs its own screen model, like the CPC's monitor in AIHawk:** how it locks to
non-standard syncs, its flyback and timebases. Its behaviour differs from the CTM644's.

**Microvitec Cub, from its service manual** (8bs.com mirror at acorn.huininga.nl):

| Model | Picture elements | Dot pitch | Tube |
|---|---|---|---|
| 1431 (TTL) / 1432 (linear) | 452 × 585 | 0.64 mm | 335 mm, in-line gun, vertical stripe |
| 1451 | 652 × 585 | 0.43 mm | |
| 1441 / 1442 | 895 × 585 | 0.31 mm | black matrix, pigmented phosphors |
| 2030 (20") | 505 × 585 | 0.8 mm | 480 mm |

- 18 MHz bandwidth.
- Line 15.625 kHz (pull-in 15-16 kHz); field 50 Hz (pull-in 45-65 Hz); 625/50 or 525/60,
  interlaced or not.
- TTL or linear RGB; composite or separate syncs of either polarity.
- Line flyback 11.8 µs (14").
- Customer controls at the rear (on/off, contrast; brightness and volume when fitted); 'D' series
  behind a front door.
- The school BBC's was the 14" 1431 (the standard resolution): its 0.64 mm stripe pitch is coarse
  enough to show. A CRT shader's mask should follow it.

**The bezel**, from the user's photo of a Cub on a BBC (local:
`tests/data/local/bbc/images/microvitec_cub_reference.png`):
- a dark charcoal case;
- a deep, softly squared surround with a rounded tube;
- a thin grey lip below the tube;
- at its left the CUB badge, its letters in blue, red and green with the Microvitec name above
  (here: **VITRINE** in their place, as decision 6/12);
- a small red push button at its right.

Procedural, in `shaders/bezel.frag.hlsl` like the others.

## Sources

- [b2 (Tom Seddon)](https://github.com/tom-seddon/b2)
- [beebjit (Chris Evans)](https://github.com/scarybeasts/beebjit)
- [jsbeeb (Matt Godbolt)](https://github.com/mattgodbolt/jsbeeb)
- [B-Em](https://github.com/stardot/b-em)
- [MAME acorn/bbcb.cpp](https://github.com/mamedev/mame/blob/master/src/mame/acorn/bbcb.cpp)
- [MAME sn76496.cpp (variant notes)](https://github.com/mamedev/mame/blob/master/src/devices/sound/sn76496.cpp)
- [Wikipedia: BBC Micro](https://en.wikipedia.org/wiki/BBC_Micro), [BBC Master](https://en.wikipedia.org/wiki/BBC_Master), [Acorn MOS](https://en.wikipedia.org/wiki/Acorn_MOS)
- [The BBC lives! FAQ (ROMs)](http://archive.retro-kit.co.uk/bbc.nvg.org/faq.php3.html)
- [BeebEm help: ROMs](https://acorn.huininga.nl/pub/software/BeebEm/BeebEm-4.14.68000-20160619/Help/roms.html)
- [stardot: b2](https://stardot.org.uk/forums/viewtopic.php?t=13081)
- [TOSEC BBC Micro complete set](https://archive.org/details/acorn-bbc-micro-complete-set-tosec)

## 11. Progress

### 2026-10-18: the machine boots, all five models

**Shared devices, each with its README and tests:**
- **`devices/cpu/m6502`:** floooh's decoder for the NMOS part (converted by
  `tools/porting/convert_m6502.py`), and a 65C12 decoder generated from it
  (`tools/porting/gen_m6502_cmos.py`).
  - Every Harte case passes (5 million, every cycle's bus access), apart from the unstable NMOS
    opcodes.
  - Dormann's functional, 65C02 and decimal tests pass.
  - The 65C12's undefined opcodes follow Dormann's test as b2 builds it. Harte's Synertek set
    differs, and the README records the choice for a later core.
- **`devices/io/via6522`:** b2's 6522, half-cycle stepped. Port A's CA2 clearing follows the
  datasheet; see the README.
- **`devices/sound/sn76489`:** b2's model of the BBC's SN76489, into the band-limited synth.
- **`devices/video/saa5050`:**
  - b2's SAA5050, with character rounding;
  - CRS selects the field's row;
  - the font is b2's hand-drawn table, not a ROM dump.
- **`devices/io/upd7002`:** the ADC. **`devices/rtc/mc146818`:** the Master's CMOS clock, from a fixed
  start.
- **The 6845** gained its cursor (R10, R11, R14, R15, R8's cursor skew).
- **The CRT monitor** gained the Cub's profile, from its service manual: a TDA1180P line timebase
  with its 7 µs coincidence gate, the TDA1170S field, interlaced rows, the line detector inhibited
  in field sync.
  - The monitor's picture is now in the savestate (it also fixed the CPC's determinism, logged for
    AIHawk).

**The core (`src/cores/bbcmicro`):**
- b2's 2 MHz cycle, and the 1 MHz bus's stretched cycles (b2's SHEILA regions per model).
- Paging: ROMSEL, the B+'s and the Master's ACCCON, ANDY, HAZEL, and the shadow screen seen by the
  MOS's VDU code.
- The Video ULA, mode 7, the keyboard (auto-scan, the startup links), the addressable latch, the
  SN76489, the joysticks (analogue on the B, B+ and Master; digital on the Compact).
- The Master's CMOS with b2's default contents (BASIC, DFS, MODE 7, no Tube).
- **All five models reach BASIC:** the B and A on OS 1.20 and BASIC II, the B+, the Master 128 (MOS
  3.20 or 3.50) and the Compact (MOS 5.10).
- **Tests (`src/cores/bbcmicro/tests`):** each model's banner, typing `PRINT 6*7` at BASIC, and the
  determinism test on the B and Master.

**Frontend:**
- the Cub bezel, from the user's photograph: a charcoal case, the CUB badge with VITRINE above it,
  the red button;
- the BBC and Master on-screen keyboards (red function keys, the Master's keypad);
- the model photographs from Commons, credited in `ui/models/README.md`.

### 2026-10-18: tape and discs

- **Tape:** the Serial ULA (beebjit's half-cycle decoder: carrier, DCD, the cassette motor relay) and
  the 6850 ACIA (`devices/io/mc6850`); UEF (`devices/storage/tape/formats/uef`) as FSK pulses (and CSW, WAV) for
  the deck. Arcadians loads with `*TAPE` and `CHAIN""`.
- **FM in the floppy layer** (`media/fm_format`), and the WD1770 reads, writes and formats FM.
- **Disc interfaces:** Acorn 1770 (DFS 2.26), Opus (DDOS 3.45), Watford (DDFS 1.53), the B+'s and the
  Master's, with b2's control latches; **the Intel 8271** (`controllers/i8271`, beebjit's
  microcode-level model) with DFS 0.90, for the Model A and B.
- **Images:** SSD, DSD, BBC, ADS/ADM/ADL/ADF (`formats/acorn`). `disk-info` lists DFS and ADFS
  catalogues.
- Chuckie Egg boots with SHIFT+BREAK on the B, B+ and Master, and through the 8271 with DFS 0.90
  (SAVE, LOAD and *CAT round-trip on it too).

### 2026-10-18: the Cub's interlace, booting, music, drive sounds

- **The Cub's interlace:** a 6845's mid-line field sync ends at a line start, so the monitor now tells
  the fields by the pulse's length (half a line over is the upper field), not by the line phase where
  it ends. Mode 7 weaves both fields instead of doubling each, which had blurred it and made it jump
  half a line when the display dropped or repeated a frame (`crt_monitor/README.md`).
- **BREAK is the PC's Insert key** (Pause is Vitrine's pause hotkey, which won). **Boot on BREAK**
  (`boot_on_break`): the keyboard link that reverses SHIFT+BREAK on the A, B and B+ (*FX255 bit 3), or
  *CONFIGURE BOOT on the Master (CMOS byte 16 bit 4): a disc boots at power-on and on BREAK.
- **An 8K ROM mirrors** in its 16K bank (a 2764 ignores A13), as DFS 0.90 needs.
- **The jukebox plays the SN76489** (VGM logs, with the noise variant from the header), and
  `jukebox rip` rips a BBC game's music as a VGM (docs/jukebox.md). The machine's chip log was
  cleared only when logging started, so every frame's writes went out again with each later frame's:
  it is cleared each frame now.
- **FSD images** (beebjit's loader): protected discs' sector dumps, with their odd IDs, deleted data,
  CRC errors, weak bits (Sherston's and Folio's) and unformatted tracks. No FSD file was at hand to try:
  the unit test builds one.
- **The disk panel and `disk-info`** show DFS files as `*INFO` does (BASIC, or load and exec with the
  I/O processor's FF), and `disk-info` reads the image inside a zip.
- **5.25" drive sounds** (`sounds/5.25inch`), synthesised and matched to measurements of a TEAC
  FD-55GFR (sounds/README.md); the Compact keeps the 3.5" set.

### 2026-10-18: the Masters' settings kept

- The Master's CMOS is kept between sessions (decision 18): `*CONFIGURE` settings survive quitting,
  in `userdata/saveram/bbcmicro-Master128-cmos.sav`, and a power cycle keeps them as the battery does.
  A movie from power-on starts from the defaults. `vitrine-cli run --save-ram FILE` for headless runs.
- **The Master Compact's PCD8572 EEPROM** (`devices/nvram/pcd8572`, b2's model with two fixes: the line
  let go after an acknowledge, and sequential reads no longer a bit late) on port B's PB4/PB5. MOS 5.10
  reads its settings over the bus (a test boots it in the mode its EEPROM says), and they are kept as
  `bbcmicro-MasterCompact-cmos.sav`. b2's defaults, with &B0 at 127.

### 2026-12-25: Olivetti's Prodest PC 128 S

- The Master Compact in Olivetti's colours, sold in Italy from 1987 (setting `machine` PC128S). One 64K ROM (`bbc.pc128s`) holds
  MOS I5.10C, ADFS I2.10C, BASIC and the utilities, in English with Olivetti's name in them.
- Its MOS marks a good EEPROM with 32h at 127, where Acorn's 5.10 has B0h; with anything else it says "Options reset" and waits for
  BREAK. Ours starts with what that reset writes: mode 129, the filing system 13 and the language 14. The settings are kept as
  `bbcmicro-PC128S-cmos.sav`.
- **Software.** MAME's list has 35 Italian disks (`tests/data/local/onemodels/pc128s` has three of them): 32 start by themselves with
  SHIFT and BREAK. Super Arcade 1's dump has its start option off and wants `*DIR` and `*EXEC !BOOT`; Future Shock's has no `!BOOT`
  and wants `*DIR` and `CHAIN "LOADER"`; the BASIC course's is a disk of lessons, `CHAIN "BASIC1"` and so on.

### 2026-12-25: a test ROM of our own

`tests/roms/bbcmicro` runs on every model without Acorn's ROMs: page 0 and the RAM, a B+'s 12K, a Master's shadow screen, its RAM at
8000 and C000 and in the sockets 4 to 7, what the sockets hold, the loops in 10 ms, a frame's length, both VIAs, the 6850, the
colours of modes 2 and 7, three tones and every key.

### 2026-10-18: b2's tests, the CPU's interrupts, the Tube

- **b2's test programs** (`src/cores/bbcmicro/tests/bbc_b2_tests.cpp`; the programs local in
  `tests/data/local/bbc/b2_tests`): each runs as b2 runs it (loaded at &1900, PAGE=&1900, OLD, RUN),
  and what it spools is compared with the file the same program spooled on a real Model B or Master.
  Every VIA test, the timings and the Master's VIA, 65C12 and NOP tests.
- **What they found:**
  - the 6502 lost an NMI edge seen just before a 7-cycle instruction (the DFS then hung: Paperboy
    stopped loading);
  - the 65C12's one-cycle NOPs don't poll interrupts;
  - the 1770's &D8 interrupt comes 32 µs on, and clears as any other.
  The CPU's and the 1770's READMEs have the detail.
- **The System Bus memory domain** (the 6502's view, read without side effects).
- **The 6502 Second Processor** (`second_processor`): the Tube ULA (`devices/io/tube`, b2's model)
  and a 65C02 at 3 MHz with 64K and its client ROM (Tube 1.10, `bbc.tube110`), on the Model B and
  the Masters (whose CMOS then says TUBE). The co-processor Elites (SNG45, Elitecopro) run.
- **Elite-A (2803) on the Master:** it hangs before the game. Its loader overwrites the Master DFS's
  workspace at &0D7A before the next *LOAD, which then reports "Not found"; bbcmicro.co.uk lists it as
  Model B only (Master "untested"). The Master version of Elite runs.

- **Kevin Edwards' protection tests (2026-10-30):** b2's drive 2 (Alien 8, Nightshade, Jetman), run as
  b2 runs them: a Model B without a disc interface, the protected loader put at &3000 at the BASIC prompt,
  then the lines b2 pastes (typed here) to move it and jump in. Each loader decrypts and checks itself and
  must reach &0E00 rather than OSBYTE 200. All three pass, with nothing changed.

- **The AMX mouse (2026-10-31):** the sync setting "AMX mouse" (not on the Master Compact) puts one on the user
  port, as b2 has it: each step toggles CB1 (X) or CB2 (Y), the user VIA's interrupt, with the direction on PB0 and
  PB2 and the buttons low on PB5-PB7; a step every 2,048 2 MHz cycles at most (b2's 976 a second, from a real Quest
  mouse). The controls "Mouse X"/"Mouse Y" (relative) and "Mouse Left/Middle/Right", bound to the host's; the GUI
  captures the host's mouse on a click. Its state is in savestates. Tested on the VIA's lines and by the
  determinism check.
- **The printer (2026-10-31):** the sync setting "Printer" puts a parallel printer on the printer port, as b2 has
  it: while the user VIA's CA2 (the MOS's strobe, in pulse mode) is low, the printer takes port A's byte, and ten
  microseconds later its ACK pulls CA1 low for one, which interrupts the MOS for the next byte (a first ACK at
  power-on tells the MOS one is there). What it prints goes out through the shared `emu::Printer` service: the
  GUI writes each session's print job to `userdata/printer/bbcmicro-<date>-<time>.prn`, and
  `vitrine-cli run --printer FILE` writes it headlessly. Tested: VDU 2 and typed text reach the printer.

- **Speech (2026-11-04):** the sync setting "Speech" (Model B and B+) fits Acorn's speech system: a TMS5220 at
  640 kHz (`devices/sound/tms5220`, ported from MAME's `tms5220.cpp`, BSD-3) reading PHROM A through a TMS6100
  (`devices/sound/tms6100`). The firmware is `bbc.phrom_a`, the CM62024 (MAME's SHA-1), local only. The wiring is
  MAME's `bbcb.cpp`:
  - the addressable latch's bit 1 is /RS and bit 2 /WS;
  - port A is the data, with the chip driving it with its status while /RS is low;
  - PB6 reads /INT and PB7 /READY;
  - the PHROM is chip select 15 of the TMS6100's space (&3C000).

  The 8 kHz output goes into the machine's synth at 7/16 of the chip's range (MAME mixes it at half beside the
  SN76489). Tested through the MOS's own OSBYTEs 159 and 158: a byte read back from PHROM A, and a word spoken
  through the PHROM's index (Read and Branch, Speak), with talk status falling after it. The chip has its own
  tests with no ROM.

- **The Music 5000 (2026-11-04):** the sync setting "Music 5000" puts Hybrid's synthesiser on the 1 MHz bus.
  Acorn's Music 500 is the same hardware. The DSP is `devices/sound/htmusic`, ported from MAME's `m5000.cpp`
  (BSD-3), and the bus decoding is as MAME has it:
  - FRED's &FCFF is the page register;
  - JIM writes the 2K wave RAM's page `(page >> 1) & 7` when the page's top nibble is 3.

  The DSP runs at 6 MHz against the 2 MHz CPU, a channel every eight clocks, and its 46,875 Hz stereo sample goes
  into the machine's synth at a quarter of its range. Ample, Hybrid's software (a ROM or the Music System disc),
  isn't included, and nothing has yet been played with it. Tested on the DSP (levels, pan, disable, underflow,
  state) and on a Model B: a square wave and a channel written over the bus sound on the left and not on the
  right.

- **Torch's Z80 Communicator (2026-12-24):** `second_processor` = "Torch Z80 Communicator" (Model B, B+ and Master 128)
  puts Torch's card (the ZEP100) in the Tube socket: `src/cores/bbcmicro/torch_card.*`, ported from MAME's
  `tube_zep100.cpp` (BSD-3).
  - The card: a Z80 at 4 MHz, 64K, an 8K ROM (CCCP 1.02), and no Tube ULA. A 6522 at &FEE0-&FEEF faces an 8255 in mode 1.
    CB2 strobes a byte in and CB1 sees it taken; CA1 sees a byte come and CA2 takes it. The Z80 reads its ROM until it
    reads a port with A2 set. An access at &FEF0 resets it: Torch's ROM reads there, where MAME has writes alone.
  - The host's ROM, MCP, reads the discs itself, so its version follows the controller: 1.20 for the 8271, 1.21 for the
    1770, 1.22 for the Master. With Opus's or Watford's interface, or none, the card is left out, and a message says so.
  - MCP's socket is above the DFS's. The MOS takes the card's VIA for a Tube ULA; MCP answers the start-up call and hides
    it from the ROMs below. The machine starts in BASIC, and `*CPN` starts CPN, Torch's CP/M.
  - Its discs are 10 x 256 in FM with CPN's own directory, as `.dsd`, or as an `.ssd` of 400K with one side after the
    other. The shelf knows one by that directory and picks the preset "Model B with a Torch Z80".
  - Torch's C-series (a BBC in a case of its own with this card) has no preset: no free photograph of one was found, and
    its own ROMs weren't looked at.

### 2026-12-30: discs for Watford's DFS

`*MLOAD` and `*MRUN`, which load a program through a buffer to where the DFS keeps its own memory, are commands of Watford's DFS alone.
93 of TOSEC's 4,319 disc images use them (*Eagle*, *Boxer*, *Centipede*, *Frogger* and others) and stop with "Bad command" on Acorn's.
The game shelf looks for the commands in the image and starts such a disc with the preset `b-watford`. Computer Concepts' *Snake*
(the copy named CSNAKE) wants that interface too but doesn't say so: choose it by hand, or use TOSEC's other copy.

### Open items

In the issue tracker, under [`core: bbcmicro`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+bbcmicro%22).
