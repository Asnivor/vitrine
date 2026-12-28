# Acorn Archimedes: research and plan

Status (2026-12-19): **working core, first version** (core id `archimedes`). A Codex worker built the CPU, the chips,
the A300/A400/A3000 family and the disc formats ([progress log](archimedes-progress.md)); the main session reviewed
it, made the A5000's floppy work and added the A540 and the ARM250 machines. Sections 1 to 6 below are the research
and plan the work started from.

What works:
- **The CPU** (`src/devices/cpu/arm/`): the ARM2, ARM3 (CP15 and its 4 KB cache) and ARM250, with N, S, I and C cycles
  reported to the machine (decision 50), a disassembler and chip tests (`[arm]`).
- **Models** (the `model` setting): the A305, A310, A440, A3000, A410/1, A420/1, A440/1 (ARM2, WD1772), the A540 (an
  ARM3 at 26 MHz on the same board, with 4 MB: one MEMC), the A5000 (ARM3 at 25 MHz, the 82C710) and the A3010, A3020
  and A4000 (ARM250, 12 MHz memory, the 82C711, the A3010's joystick ports). **OS** (the `rom` setting): Arthur 0.30 and
  1.20, RISC OS 2.00, 2.01, 3.00, 3.10, 3.11 and the diagnostic ROMs; the ARM250 machines use their own 3.11.
- **MEMC** (the page table, DRAM row timing, ROM waits, video, cursor and sound DMA), **IOC** (timers, interrupts,
  KART, I2C to the PCF8583 CMOS and clock), **VIDC** (programmable timing, 1 to 8 bpp, palette, cursor, the eight
  logarithmic sound channels in stereo), the keyboard and mouse at protocol level, an on-screen keyboard.
- **Discs**: ADF (D/E 800 KB, F 1.6 MB on the Super I/O machines), written back as ADF; JFD and APD (MAME's formats,
  BSD-3-Clause), SCP and IPF as flux, read-only. Repton 3 (ADF, APD), Fireball II (JFD) and Hoverbod reach their
  titles on the A310; the A5000 catalogues discs.
  An ADF may be without the blank end of its disc, or have a sector or two too many: about one in five of TOSEC's do
  (Elite, Lemmings and Sim City among them).
- **Discs start by themselves**: at the desktop, F12 and `Run ADFS::0.$.!Game` start the application that is named for the
  image, or a `!Boot` file, or the first application; any other disc has its folder opened. Arthur's desktop has no command line.
  The shelf takes an A420/1 with 2 MB for a game, and an A5000 for a high density disc.
- **Hard disks** (2026-12-27): ST-506 drives of 256-byte sectors on the HD63463 (A440, A410/1, A420/1, A440/1), and IDE (A5000,
  A3020, A4000). `vitrine-cli media create adfs-st506 new.hdf --size 40` (10 to 64 MB) and `adfs-hard-disk` (IDE, 10 to 500 MB)
  make them ready formatted, as does the media tool. The shape comes from the disk's ADFS record. When a disk is fitted or
  taken out, the count of drives, the first drive and "boot" in the CMOS memory are set to match, as its owner would with
  `*Configure`; the CMOS memory is now kept with the machine. ADFS takes the first ST-506 drive to be the controller's unit 1.
- Savestates that replay, memory views, registers, disassembly, trace, exec and step hooks, the AKF12-style bezel.

**The A5000's floppy** (fixed in review): RISC OS 3.11's ADFS waits, after resetting the controller, for the four
Sense Interrupts (C0 to C3) a PC controller gives with READY tied, so the shared uPD765 gained `ready_all_units`; it
needs the drive's index pulse on IOC's IF input (MAME wires it so on the 82C711 machines); the 82C710's ST3 reports two
sides; and it tells densities apart by trying 500 kbit/s first, so the uPD765 gained `data_rate_kbps`, with which a
track recorded at another rate reads no address marks. The ARM3's cache hits now let queued MEMC DMA proceed (it used
to pile up and stall the CPU for thousands of clocks at once, starving the floppy's FIQ).

Open items:
- ~~**An empty drive on the Super I/O machines**~~ (fixed 2026-12-21): `*CAT` with no disc hung the A5000, A3010,
  A3020 and A4000. The Digital Input Register's disk-changed bit read as set for an empty drive (as MAME's 82C710
  has it); RISC OS 3.11's ADFS then never gave up, where with the bit clear it tries the drive and says "Drive empty",
  as the real machines do (tests `[emptydrive]`). Why the hardware differs from MAME is not known. (The ARM250
  machines' keys, once thought ignored, work: test presses of one frame were lost because RISC OS 3.11 on the A3010 is slow to acknowledge
  the keyboard's bytes; the keyboard now keeps a press until it has sent it, as its own controller does, and a press
  of a few frames, as anyone's, types normally.)
- **Hard discs**: the A540's SCSI, a second drive on the others, and formatting with Acorn's HForm, which was not to hand.
- **The A540's 16 MB** (slave MEMCs), the A4 portable, the 8051 keyboard firmware (the protocol is emulated instead),
  podules (the joystick interfaces for the A3000 and A5000 among them), serial, printer, Econet.
- **IPF** is accepted and decoded through Vitrine's IPF reader, but no Archimedes IPF was to hand to test it.
- **Lag frames** count KART reads, and RISC OS reads the keyboard only when it sends something, so most frames lag.
- **Timing**: the timing-sensitive demos and games have not been checked against the data manual's cycle counts.

This document records what a core needs and what is to hand. The references, firmware and media listed below are
downloaded outside the repository, or in the gitignored `tests/data/local`.

## 1. The machines

| Model | Year | CPU | Chips | OS in ROM | Discs |
|---|---|---|---|---|---|
| A305, A310 | 1987 | ARM2, 8 MHz | MEMC1, VIDC1, IOC | Arthur 1.20, later RISC OS 2 | WD1772, 3.5-inch 800 KB (ADFS D/E) |
| A410, A420, A440 | 1987 | ARM2, 8 MHz | MEMC1, VIDC1, IOC | as above | WD1772; ST506 hard disc (HD63463) on the A440 |
| A3000 (BBC A3000) | 1989 | ARM2, 8 MHz | MEMC1a, VIDC1a, IOC | RISC OS 2 | WD1772 |
| A410/1, A420/1, A440/1 | 1989 | ARM2, 8 MHz | MEMC1a, VIDC1a, IOC | RISC OS 2 | WD1772; ST506 |
| A540 | 1990 | ARM3, 26 MHz (4 KB cache) | MEMC1a, VIDC1a, IOC | RISC OS 2 / 3 | WD1772; SCSI |
| A5000 | 1991 | ARM3, 25 MHz | MEMC1a, VIDC1a, IOC, IOEB, 82C710 | RISC OS 3.0 / 3.1 | 82C710 (1.6 MB ADFS F); IDE |
| A3010, A3020, A4000 | 1992 | ARM250, 12 MHz (ARM2 + MEMC + VIDC + IOC on one chip) | ARM250, 82C710/711 | RISC OS 3.1 | 82C710/711; IDE on the A3020 and A4000 |
| A4 (portable) | 1992 | ARM3, 24 MHz | as the A5000, plus LCD controller and battery manager | RISC OS 3.1 | 82C710 |

The R140, R225 and R260 (RISC iX Unix workstations) and the A500 development machine are out of scope.

**Suggested scope:** first the A310/A3000 family (ARM2, MEMC1a, VIDC1a, IOC, WD1772, RISC OS 2 and 3.1), which runs
nearly all the games; then the A5000 (ARM3, 82C710); then the ARM250 machines. The A540 and the hard discs later.

## 2. The hardware a core needs

- **ARM2** (VLSI VL86C010; ARMv2): 26-bit addressing with the PSR in R15, 16 registers with banked FIQ/IRQ/SVC
  registers, a three-stage pipeline (R15 reads PC+8), the barrel shifter, MUL/MLA (Booth, 2-bit steps), LDR/STR,
  LDM/STM, B/BL, SWI, coprocessor instructions (undefined-instruction trap with none fitted; the FPA comes later).
  **Timing is in N (non-sequential), S (sequential), I (internal) and C (coprocessor) cycles**: the data manual's
  instruction-cycle tables give each instruction's sequence, and MEMC turns each cycle into clocks (S-cycles in DRAM
  page mode are one 8 MHz clock, N-cycles two; ROM is slower, by MEMC's ROM-speed setting). The Archimedes's
  speed, and the timing of every game's raster tricks, come from this.
- **ARM3** (VL86C020; ARMv2a): ARM2 plus SWP and a 4 KB unified cache with its coprocessor 15 control registers
  (cacheable areas, flush), running at a faster clock than memory: cache hits at the CPU's clock, misses at MEMC's.
- **ARM250**: ARMv2a (no cache) with MEMC, VIDC and IOC on one chip, at 12 MHz.
- **MEMC** (VL86C110): DRAM control, the logical-to-physical page table (a 128-entry CAM, page sizes 4, 8, 16 or
  32 KB by RAM size, protection levels by processor mode), the video, cursor and sound DMA (address registers, DMA
  stealing memory cycles from the CPU), ROM access speed, the OS-mode bit.
- **VIDC1/1a** (VL86C310): the display timing registers (fully programmable: the modes are set up by RISC OS), 1, 2,
  4 and 8 bits per pixel, a 16-entry palette of 12-bit colours (8 bpp uses the palette for the low 4 bits), the
  border colour, the 32-pixel-wide hardware cursor with three colours, the pixel clock from 24 MHz (and 25.175/36 MHz
  on monitors that need them); **sound**: 8 channels of 8-bit logarithmic (µ-law-like) samples fed by MEMC's sound
  DMA, each channel with a stereo image position, the sample rate register.
  **The monitor** (2026-12-20, a cosmetic setting): Standard (15 kHz), the AKF18 multiscan (15-38 kHz, the default) or VGA
  (31 kHz). The VIDC's line and field rates are checked against it once a frame (`devices/video/multisync_monitor`): a
  mode it can't take shows black, and a change of mode blanks for half a second while the multiscan locks.
- **IOC** (VL86C410): IRQ and FIQ control (status, request, mask), four 16-bit timers at 2 MHz (timer 0 the
  centisecond tick, timer 3 the keyboard serial clock), the keyboard serial link (KART), the I2C bus to the PCF8583
  CMOS RAM and clock, the control register, the podule and expansion card selects.
- **Keyboard**: a separate unit with an Intel 8051 (MAME dumps its ROM) talking to IOC by a handshaking serial
  protocol (the TRM documents it), plus the mouse (quadrature counts sent by the keyboard). It can be emulated by
  its protocol (as other Archimedes emulators do), or by running the 8051 (Vitrine has no MCS-51 yet; MAME's is BSD-3).
- **Floppy**: WD1772 (A3xx, A4xx, A3000; reuse `src/devices/storage/floppy/controllers/wd1772/`), the 82C710/711
  (A5000 and ARM250 machines: a PC-style uPD765-compatible controller; reuse the uPD765). Formats: ADF (ADFS D/E
  800 KB, F 1.6 MB, DOS), **JFD** (JASPP's protected-disc format: most commercial games in TOSEC), **APD** (MAME's
  list), and flux (SCP in TOSEC; Vitrine's flux support).
- **Joysticks**: none built in; the A3000's and A5000's own joystick interfaces, and the RTFM/Ace podules, for the
  games that use them. The mouse is the main pointer.
- Podules, Econet, serial (6551 on the A3xx/A4xx), printer: as needed.

## 3. Sources and their licences

| Source | Covers | Licence | Use |
|---|---|---|---|
| MAME `src/mame/acorn/aa310.cpp`; `src/devices/machine/acorn_memc.*`, `acorn_ioc.*`, `acorn_vidc.*`, `archimedes_keyb.*` | the machines, MEMC, IOC, VIDC1/1a/20, keyboard | **LGPL-2.1-or-later** | portable into GPL-3.0-or-later (keep the notice, SPDX `LGPL-2.1-or-later`, `Derived from:`, the `Modifications:` line) |
| MAME `src/devices/cpu/arm7/` (ARM2, ARM250, ARM3 as arm7 variants with `ARCHFLAG_MODE26`) | the CPU's behaviour | BSD-3-Clause | portable; **not cycle-timed** in N/S/I cycles, so timing comes from the data manual |
| MAME `src/lib/formats/acorn_dsk.*`, `apd_dsk.*`, `jfd_dsk.*` | ADF, APD, JFD images | BSD-3-Clause | portable |
| MAME `src/devices/cpu/mcs51/`, `machine/pcf8583.*`, `i2cmem.*`, `wd_fdc.*` | 8051, CMOS clock, I2C | BSD-3-Clause | portable |
| ArcEm (`github.com/ArcEm-emu/ArcEm`): `armemu.c`, `arminit.c`, `armsupp.c` (ARM's ARMulator 1.0) | ARM2/3 behaviour | GPL-2.0-or-later (stated in each file) | portable; a second opinion on the CPU |
| ArcEm's Archimedes hardware (`arch/*.c`: MEMC, VIDC, IOC, keyboard, FDC) | the machine | no version in the files; they point to a GPL v2 `COPYING` | **not usable**: treated as GPL-2.0 only, like WinUAE |
| Arculator (Sarah Walker) | the most accurate Archimedes emulator (cycle timing, MEMC) | **GPL-2.0 only** | **not usable**: never read it for porting |
| RPCEmu | the Risc PC (ARM610/710, IOMD, VIDC20), not the Archimedes | GPL-2.0-or-later | not needed |
| VLSI *Acorn RISC Machine Family Data Manual* (1990) | ARM2, ARM3, MEMC, VIDC, IOC: registers, **instruction cycle tables**, bus timing | documentation | the primary reference for timing |
| Acorn *A3000 Technical Reference Manual*, *Archimedes 500 Series / R200 TRM* (1990), *Archimedes 300 Series Service Manual* (1988) | the boards, memory map, keyboard protocol, I2C, podules, the diagnostic ROMs | documentation | the primary reference for the machines |

## 4. What is to hand (local)

- **References:** `G:\Repos\vitrine-wt\tools\newcores\ref\archimedes\`:
  - `mame/`: `aa310.cpp`, the MEMC, IOC, VIDC and keyboard sources, the arm7 core files, the MCS-51 files, PCF8573/
    PCF8583/I2C, `wd_fdc.*`, the podule slot, the disc formats and MAME's three software lists;
  - `arcem/`: ArcEm's whole source (only its ARMulator files may be used);
  - `docs/`: the VLSI data manual (PDF and OCR text), the A3000 TRM, the 500/R200 TRM and the 300 service manual.
- **Firmware:** `tests/data/local/firmware/archimedes/`, MAME's split sets: `aa310_*` (Arthur 0.30 and 1.20, RISC OS
  2.00, 2.01, 3.00, 3.10, 3.11, the diagnostic ROMs, and CMOS defaults for Arthur, RISC OS 2 and 3), `aa5000_*`,
  `aa3010_*` (RISC OS 3.11 on two 1 MB ROMs), `aa4_*`, and the keyboard's 8051 ROM. The A305, A440, A3000, A540 and
  A3020 sets share the A310's ROMs.
- **Media:** `tests/data/local/archimedes/`: TOSEC Games `[ADF]` and `[JFD]`, Demos `[ADF]`, Applications `[ADF]`,
  Compilations Games `[ADF]`, Operating Systems (255 ADF, 132 JFD); MAME's `archimedes` list (608 ADF, 41 APD) and
  `archimedes_rom`, unzipped.

## 5. Phases

1. **ARM2 CPU** as a shared device (`src/devices/cpu/arm/`): the ISA, the banked registers, exceptions, the pipeline,
   N/S/I/C cycle reporting through its `Link` (as the Z80's), a disassembler, chip-level tests (hand-written
   instruction tests against the data manual, plus ARMulator's behaviour as a cross-check).
2. **A310 boots RISC OS 2 / 3.1 to the desktop**: MEMC (the page table, DMA, timing), IOC (timers, interrupts,
   I2C/CMOS), VIDC (modes, palette, cursor), the keyboard and mouse (protocol level first).
3. **Floppies**: the WD1772, ADF and JFD; games from TOSEC to their title screens.
4. **Sound**: VIDC's 8 log channels with stereo positions through `StereoSynth`.
5. **The A3000 and A5000** (ARM3 with its cache; the 82C710), then the ARM250 machines.
6. Accuracy: MEMC's cycle timing against the data manual, the timing-sensitive demos and games.

## 6. Delegation

Phases 1 to 4 fit one Codex (Astra) worker under the auto-resume wrapper, with the brief pointing at section 4's
folders. The CPU is the largest part and the most checkable: it could go first as its own run, merged and reviewed
before the machine starts.
