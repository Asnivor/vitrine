# Commodore Amiga: research and plan

Status (2026-12-19): **research and plan; work starting.** The main session builds this core itself (the user's
choice). Accuracy is the priority.

## 1. The machines

| Model | Year | CPU | Chipset | Kickstart | Notes |
|---|---|---|---|---|---|
| A1000 | 1985 | 68000, 7.09 MHz PAL / 7.16 MHz NTSC | OCS | 1.0-1.3 loaded from disk into the WCS (256 KB "writable control store"); a boot ROM | 256 KB chip RAM |
| A500 | 1987 | 68000 | OCS (8370/8371 Agnus) | 1.2, 1.3 | 512 KB chip; the A501 trapdoor 512 KB "slow" RAM; ECS Agnus 8372A on later boards |
| A2000 | 1987 | 68000 | OCS, later ECS | 1.2, 1.3, 2.04 | Zorro II slots, the CPU slot |
| A500+ | 1991 | 68000 | ECS (8375 Agnus, 8373 Denise) | 2.04 | 1 MB chip; the RTC |
| A600 | 1992 | 68000 | ECS | 2.05 | Gayle (IDE, PCMCIA) |
| A3000 | 1990 | 68030, 25 MHz | ECS | 2.04 / 3.1 | later |
| A1200, A4000, CD32 | 1992-93 | 68EC020 / 68030 / 68040 | AGA (Alice, Lisa) | 3.0 / 3.1 | later; AGA is not in vAmiga |

**Order:** the A500 (OCS, Kickstart 1.3) first, as almost every game and demo targets it; then the A1000, A2000,
A500+ and A600 (ECS); AGA later, from MAME's BSD-3 `amigaaga.cpp` and the AGA documentation.

## 2. The hardware

- **68000**, clocked at half the colour clock's double (7.09379 MHz PAL); every chip-RAM and custom-register access
  takes a bus slot that Agnus may give to DMA instead, so the CPU waits.
- **Agnus**: the beam counter, the DMA slot allocation per colour clock (refresh, disk, audio, sprites, bitplanes,
  copper, blitter, CPU), the **Copper** (WAIT/MOVE/SKIP), the **Blitter** (area mode with minterms, shifts, masks,
  fill; line mode), chip RAM addressing (512 KB OCS, 1 MB/2 MB ECS).
- **Denise**: bitplanes (1-6 planes, lores/hires, EHB, HAM6, dual playfield), 8 sprites with attached mode, priority,
  collision detection, the palette (32 entries of 12 bits), scrolling, data fetch timing, ECS's superhires and
  productivity modes.
- **Paula**: 4 audio channels with DMA (8-bit samples, per-channel period and volume, modulation), the floppy disk
  controller (MFM by DMA, the sync word), the UART, the interrupt controller (INTENA/INTREQ to IPL levels), the
  potentiometer counters.
- **CIAs** (two 8520s): timers, the 24-bit TOD (binary, not BCD as the 6526), the keyboard's serial port, the drive
  control lines, the parallel port, the overlay and LED bits.
- **Gary** (address decoding, the bus timeout), the **RTC** (A500+, A2000, A3000), slow RAM, Zorro II, Gayle (A600).
- **Floppy drives**: 3.5-inch DD, 300 rpm, MFM tracks read and written by Paula's DMA; ADF images, plus extended ADF,
  and the copy-protected formats (IPF is out: the CAPS library's licence does not fit).
- **Keyboard** (6570 MCU, a serial protocol through CIA-A), **mouse** and **joysticks** (quadrature counters in
  Denise's JOYxDAT, buttons on CIA-A and Paula's POT lines).
- **Video output**: PAL 312/313 lines (interlace: long and short frames), NTSC 262/263, 227.5 colour clocks a line.

## 3. Sources and their licences

| Source | Covers | Licence | Use |
|---|---|---|---|
| **vAmiga** core (`Core/`, Dirk W. Hoffmann) | the whole OCS/ECS machine: Agnus with the copper, blitter and DMA sequencer, Denise, Paula (audio, disk, UART), the CIAs, memory, Zorro, the drives, keyboard, mouse, joysticks, media formats | **MPL-2.0** (the app around it is GPL-3.0-or-later) | **the primary source.** MPL-2.0 is GPL-compatible (its "Secondary Licenses" clause; no file is marked incompatible). Ported files keep their MPL-2.0 notice and SPDX `MPL-2.0`, with `Derived from:` and `Modifications:` lines; MPL's file-level terms mean our changes to those files stay under MPL-2.0 too |
| **Moira** (Dirk W. Hoffmann) | 68000 to 68040, cycle-exact on the 68000, verified against MAME, Musashi, UAE and the SingleStepTests suite | **MIT** | **the CPU.** Vendored under `src/devices/cpu/m68000/` |
| MAME `src/mame/amiga/` (`amiga_v.cpp`, `amiga_m.cpp`, `paula.cpp`, `paulafdc.cpp`, `agnus_copper.cpp`, `amigaaga.cpp`, `akiko.cpp`) | the machines, AGA, CD32 | BSD-3-Clause (`amiga.cpp` GPL-2.0-or-later; `gayle.cpp` GPL-2.0-or-later) | portable; AGA and CD32 later |
| **WinUAE / UAE** (Toni Wilen, Bernd Schmidt) | the reference Amiga emulator | **GPL-2.0, no "or later"** (the files name no version; the repository's `COPYING` is GPL v2) | **not portable** (rule 3). Its binary can be run as a behavioural reference; its source is not read for porting |
| FS-UAE, libretro-uae, Hatari's CPU (WinUAE's) | | GPL-2.0 | not portable, as WinUAE |
| **vAmigaTS** | about 700 test programs (ADFs) with reference pictures from real A500s and A1000s: Agnus DMA, copper, blitter, Denise, sprites, CIAs, Paula, CPU timing | GPL-3.0 | **test data** (local only, not committed): the accuracy suite |
| **SingleStepTests m68000** (in Moira's `Tests/ThirdParty`) | 260,000 recorded 68000 instructions: registers, memory, cycles and every bus access | MIT | the CPU's test data (local) |
| *Amiga Hardware Reference Manual* (3rd ed.), *M68000 User's Manual* | the chips' registers and timing; the CPU's timing | documentation | the primary references |

## 4. What is to hand (local)

- **References:** `G:\Repos\vitrine-wt\tools\newcores\ref\amiga\`: `vAmiga/` (whole repository), `Moira/` (with its
  tests and the SingleStepTests data), `vAmigaTS/` (the test ADFs and reference pictures), `WinUAE/` (reference only,
  see above), `mame/` (MAME's driver files and software lists).
- **Firmware:** `tests/data/local/firmware/amiga/`, MAME's split sets: `a1000_*` (the boot ROM), `a500_*` (Kickstart
  1.2 `315093-01`, 1.3 `315093-02`, 2.04 `390979-01`, 3.1 `kick40063`, the Logica diagnostic), `a2000_*`, `a500p_*`,
  `a600_*` (2.05), `a1200_*`, `a3000_*`, `a4000_*`, `cd32_*`, `cdtv_*`.
- **Media:** `tests/data/local/amiga/tosec/Commodore/Amiga/`: Workbench (every release) and Emerald Mine. More games
  are fetched one by one from TOSEC's 17 GB `[ADF]` set as the work needs them.

## 5. Design in Vitrine

- **CPU:** Moira, vendored with its MIT notice in `src/devices/cpu/m68000/moira/`, configured with
  `MOIRA_VIRTUAL_API false` (no virtual calls: the bus functions are bound at compile time) and
  `MOIRA_PRECISE_TIMING true`. Moira binds its bus functions by namespace, so each machine that uses it (the Amiga,
  later the Atari ST) compiles its own copy in its own namespace (`MOIRA_NAMESPACE`). Moira's `sync(cycles)` hook runs
  the custom chips up to the CPU's next bus access, as vAmiga does.
- **Custom chips:** ported from vAmiga into `src/cores/amiga/` (Agnus, Copper, Blitter, Denise, Paula, the DMA
  sequencer) and the CIAs as an 8520 variant beside `src/devices/io/cia6526/` (or a port of vAmiga's, whichever
  matches the 8520 better; decided when the CIA is done). Restyled to `docs/code-style.md`; vAmiga's own framework
  (its options system, message queue, threads, RetroShell, debugger) is left out.
- **Audio:** Paula's four channels into `StereoSynth` at their exact periods (no resampling filters in floating
  point); the A500's LED filter and the fixed low-pass as a cosmetic setting.
- **Video:** the full overscan area at the colour clock's pixel rate; lores pixels doubled; interlace by long and short
  frames.
- **Determinism:** vAmiga's random number use (drive head noise, power-on RAM) is seeded from SyncSettings and saved.

## 6. Phases

1. **A0: Moira** in `devices/cpu/m68000/` with the SingleStepTests suite as Catch2 tests (registers, memory, cycles).
2. **A1: the A500 boots Kickstart 1.3** to the insert-disk picture: memory and Gary, the CIAs, Agnus's beam and DMA,
   the Copper, Denise's bitplanes and palette, Paula's interrupts.
3. **A2: floppies**: Paula's disk DMA, the drive mechanics, ADF read and write; Workbench 1.3 boots.
4. **A3: the Blitter, sprites, audio**, keyboard, mouse and joysticks; games from TOSEC.
5. **A4: vAmigaTS** as a regression suite (pictures compared with the real A500's).
6. **A5: the A1000, A2000, A500+ and A600** (ECS Agnus and Denise, 1 MB chip RAM, the RTC, Gayle).
7. **A6 (later): AGA** (A1200, A4000, CD32) from MAME's BSD-3 code and the AGA documentation; 68020/030 in Moira.

## 7. Open questions

- AROS's free Kickstart replacement (AROS Public License, MPL-1.1-based) as bundled firmware: a separate file, not
  linked, but its licence needs checking before anything ships.
- Copy-protected originals: extended ADF covers most; IPF needs a licence-clean decoder.
