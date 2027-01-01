<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Amstrad CPC core

A port of CPCHawk, a C# core by Vitrine's author, to Vitrine's C++, started 2026-10-17. Everything in CPCHawk is the
author's own code, so the ported files
carry Vitrine's plain GPL-3.0-or-later header with no BizHawk notice (decision 17).

## 1. Models

| Value (CPCHawk's `MachineType`) | Machine | CRTC (default) | Gate Array | RAM | ROM |
|---|---|---|---|---|---|
| `CPC464` | CPC 464 | type 0 | 40008 | 64K | OS 464, BASIC 1.0 |
| `CPC464Spanish` | CPC 464 (Spanish) | type 0 | 40008 | 64K | OS 464 (Spanish), BASIC 1.0 |
| `CPC472` | CPC 472 | type 0 | 40008 | 64K | OS 664, BASIC 1.1 (664) |
| `CPC472Spanish` | CPC 472 (Spanish keyboard) | type 0 | 40008 | 64K | OS 464 (Spanish), BASIC 1.0 |
| `CPC664` | CPC 664 | type 0 | 40008 | 64K (no PAL) | OS 664, BASIC 1.1 (664), AMSDOS |
| `CPC6128` (default) | CPC 6128 | type 1 | 40010 | 128K (320K/576K expansions) | OS 6128, BASIC 1.1, AMSDOS |
| `CPC464Plus` | 464 Plus | type 3 (only) | 40489 ASIC | 64K | the cartridge (a system cartridge when none) |
| `CPC6128Plus` | 6128 Plus | type 3 (only) | 40489 ASIC | 128K | the cartridge (a system cartridge when none) |
| `GX4000` | GX4000 | type 3 (only) | 40489 ASIC | 64K | the cartridge (none: the empty port) |
| `KCCompact` | KC compact (section 8) | type 0 | none: TTL and a CIO | 64K, 128K with its floppy unit | KC OS, BASIC 1.1, AMSDOS with the unit |
| `Aleste520EX` | Aleste 520EX (section 9) | type 0 | none: TTL, two crystals | 512K | its own 64K: OS, BASIC 1.1, AMSDOS, MSX-DOS loader |

The setting values are CPCHawk's names, so its settings and movies read the same. CPCHawk has no CPC 472 and no Spanish 464.

The CPC 472 is a 464 with a daughterboard, which holds the ROM and a memory chip that is connected to nothing: Spain taxed
computers with 64K or less. The early ones have a British keyboard and the 664's ROM, the later ones a Spanish keyboard and a
Spanish version of the 464's system ROM. The Spanish 464 that followed is the same machine without the chip. That ROM
differs from the English one in 97 bytes: what five keys type, and the shapes of Ñ, ñ and the peseta sign. They stand where the
English ROM has &A1, &AB and the pound (&A3).

## 2. Where things are

**Shared devices** (usable by later machines):
- `devices/video/crtc6845/`: the 6845 in its five CPC variants, one frame engine with per-type traits.
  The BBC Micro will use it.
- `devices/video/crt_monitor/`: the CRT monitor: beam, horizontal PLL, vertical oscillator, light gun
  sensor, picture controls. A `Profile` per monitor; the CTM644 is the first.
- `devices/io/ppi8255/`: the 8255 in mode 0, with the Plus ASIC's quirks.
- `devices/logic/pal16l8/`: the 6128's memory-mapping PAL.
- `devices/sound/sp0256/`: the SP0256 speech chip (SSA-1, Dk'tronics).
- `devices/storage/floppy/filesystems/cpm/`: a CP/M volume (AMSDOS, ParaDOS and IBM formats) read and
  written through a FluxDisk, for the M4's SD card.

**The core** (`cores/amstradcpc/`):
- `machine.{h,cpp}`: the machine: memory and paging, ports, the frame loop, the tape, the drives,
  reset, `.sna` snapshots, state.
- `gate_array.cpp`: the Gate Array (16 MHz phases, R52 and the interrupt, C-HSYNC and C-VSYNC, pixel
  output).
- `asic.cpp`: the Plus ASIC (unlock, register page, palette, PRI, split, sprites, DMA sound, soft
  scroll).
- `m4_board.{h,cpp}`: the M4 Board's microcontroller, for its SD card.
- `media.{h,cpp}`: `.cpr`/`.bin` cartridges, AMSDOS files (put on a disc), sideways ROMs.
- `keyboard.{h,cpp}`: the on-screen keyboard (shape `cpc`).
- `amstrad_cpc.cpp`: the core (settings, controller, media slots, services).

The CPU is the shared Z80, with `IoOnThirdMicrosecond` on (ACCC 4.4.3).

## 3. Controls, settings, media

**Controls** are CPCHawk's names and order ("AmstradCPC Controller"):
- the joysticks;
- the keys (not on the GX4000);
- the light gun's "Phazer X", "Phazer Y" and "Phazer Trigger", when one is fitted;
- "Mouse X", "Mouse Y", "Mouse Left", "Mouse Middle" and "Mouse Right", with the AMX mouse;
- Reset and Power;
- the datacorder (not on the GX4000);
- the disc drive (6128, 664, 6128 Plus);
- "Drive B: ..." when the FD-1 is fitted.

**Sync settings:**
- model;
- CRTC type (Default, 0, 1, 1-B, 2, 3, 4; the Plus range is type 3 whatever is chosen);
- border (the CTM's visible window, or the whole signal);
- memory expansion (6128);
- power-on RAM (DRAM pattern or zeroed);
- auto start/stop tape;
- tape load speed (Accurate, Turbo) and the turbo multiplier;
- second drive (FD-1);
- M4 Board (6128);
- speech synthesiser (SSA-1, Dk'tronics);
- light gun (Trojan, Magnum, West Phaser, Gun Stick);
- AMX mouse, on the joystick port (`devices/io/amx_cpc_mouse`). *AMX Art* and *Stop Press* were tried with it. The left button is
  the maker's Execute, the middle one Move and the right one Cancel.

**Settings:**
- AY panning and volume;
- the monitor (CTM644 colour, GT65 green screen);
- brightness, contrast and V-Hold;
- blending frames;
- tape volume;
- the printer port DAC;
- Cheetah's Amdrum (2026-10-31): a ZN428 8-bit DAC, unsigned, written at any `&FFxx` (MAME's decoding: the
  Amdrum software leaves the PPI's port C in the low byte), through `devices/sound/dac`. Its volume; 0 leaves it
  unconnected. It is a setting, as the printer DAC is: output only, so it never changes the emulation.
- **A printer (2026-11-01):** the sync setting "Printer" plugs one into the Centronics port, printing to a file
  through the shared `emu::Printer` service (the GUI's `userdata/printer/amstradcpc-<date>-<time>.prn`,
  `vitrine-cli run --printer FILE`). It is a sync setting because the firmware reads its BUSY (PPI port B bit 6,
  low with it fitted, high without). The firmware's MC PRINT CHAR (6128 OS &0845) writes the byte with bit 7 clear,
  then set, then clear: the printer takes bits 0-6 as bit 7 rises. The reset's &7F strobes nothing. Tested:
  `PRINT #8,"hi"` gives "hi" then CR LF.

**Media slots:**
- **Drive A**, and **Drive B** with the FD-1: discs in any format the floppy subsystem reads. AMSDOS
  files (`.bas`, `.bin` with a header) go on a fresh DATA disc.
  - **3" or 3.5" drives** (sync settings *Drive A*, *Drive B*; 2026-10-18), as the Spectrum's +3
    does it: the CPC's own 3" (one head, 40 tracks), or a fitted 3.5" (two heads, 80 tracks), the
    aftermarket mod. A double-sided image is two discs for a 3" drive (one per side) and one for a
    3.5". A disc no 3" drive could read (more than 42 tracks) turns a 3" drive into a 3.5" one while it
    is in, with a message, and the next 3" disc brings the 3" back; the setting is never changed.
  - The disc panel lists drive A's queue to switch between, as the Spectrum's does.
- **Tape:** `.cdt`, `.tzx`, `.csw`, `.wav`.
- **Cartridge:** `.cpr` or `.bin`. Putting one in power-cycles the machine.
- **Snapshot:** `.sna`, applied at once.

**Artwork** (2026-10-18): box art, the title screen and an in-game shot from libretro's thumbnail sets
(`thumbnails.libretro.com`, "Amstrad - CPC"; "Amstrad - GX4000" for cartridges), by the medium's
TOSEC-style name: the name is what is sent. The sets carry no licence of their own; they are scans
of the publishers' packaging, fetched for the user's copy and cached, as the Spectrum's are.
- **Expansion ROM:** a sideways ROM in the first free upper slot (6 down to 1), then a power cycle.

**Bezels:** from the cosmetic setting *Monitor or TV* (`display`), which also picks the tube:
- Auto (the default): the CTM644 for the 464, 664 and 6128, the white Plus monitor for the 464 Plus
  and 6128 Plus, and the white portable TV for the GX4000;
- or any of: the CTM644; the GT65 (with the green screen); the Plus monitor; a TV through Amstrad's
  MP-1/MP-2 modulator, the black portable or the white one (2026-10-18; it replaced the setting
  `monitor`, so older configs start from Auto).

**The tubes** (the CRT picture style's phosphor mask; View > Phosphor mask turns it off on any monitor):
- **CTM640/CTM644:** the 6128's service manual (the CTM644's parts list) names its tube "C.R.T. 3701B22-TC20"
  (part 170307): a 370 mm (14") EIAJ-type colour tube with standard P22 phosphors, of the family of Toshiba's
  slot-mask, in-line-gun 14" TV tubes. No data sheet for it was found, so its mask is drawn as a TV-grade slot
  mask of about 0.65 mm (385 triads across the picture): an estimate. It fits the CTM's soft mode 2.
- **GT64/GT65:** the green tube, "310GNB31" (a 12" tube with P31 green phosphor), is monochrome: no mask.
- **The Plus monitor and the portable TVs:** 14" TV-grade tubes, estimated the same way (the TVs about
  0.7 mm).

The manual is kept locally in `tests/data/local/amstradcpc/ref/monitors/` (Amstrad's copyright; archive.org).

## 4. Firmware

- `firmware/amstradcpc/` ships Amstrad's ROMs (permission in its README).
- The M4 ROM and the SP0256-AL2 stay local, in `tests/data/local/firmware/amstradcpc/`. They are also
  copied into each build's `userdata/firmware/amstradcpc/`.

## 5. Where Vitrine differs from CPCHawk

These are deliberate. Hardware behaviour wins over sync with CPCHawk's movies.

1. **Lag frames.** CPCHawk never sets `InputRead`, so every frame is a lag frame. Vitrine counts a
   frame as polled when the PSG's port A (the keyboard) is read.
2. **The 464's FDC ports.** On a 464 (and 464 Plus), an IN from &FB7E or &FB7F dereferences a null
   disc controller in CPCHawk. Vitrine floats the bus there.
3. **`GateArrayUnlocked` is in the state.** CPCHawk doesn't save it, so a state loaded on an unlocked
   Plus has RMR2 closed until the next register-select write.
4. **The tape runs with a disc in the drive.** CPCHawk only cycles the tape when drive A is empty;
   on hardware `|TAPE` loads with a disc in.
5. **Light gun "Auto"** is not offered: it relied on BizHawk's game database, which Vitrine has none
   of.
6. **Media after boot.** Cartridges, snapshots and ROMs go in at run time. A cartridge or ROM
   power-cycles the machine, as fitting one with the power on would not be done. The M4's SD card is
   drive A's queue as it stands.
7. **Sound** goes through Vitrine's one band-limited synth: AY, tape, printer DAC, Amdrum and speech, timed
   in CPU cycles into the frame. The speech level is a third of full scale, as the beeper's.

## 6. Tests

Ported from CPCHawk's own tests. The Shaker suites are not ported: the
user's call, as they take hours and were the basis of weeks of work in CPCHawk. Tests that need media
that isn't in the repository (commercial cartridges and discs, the M4 and SP0256 ROMs) are tagged
`[local]` and skip without it. The longest are hidden behind `[.slow]`.

| Vitrine file | From CPCHawk |
|---|---|
| `devices/video/crtc6845/tests/crtc6845_tests.cpp` | CpcCrtcTests |
| `devices/video/crtc6845/tests/crtc6845_counting_tests.cpp` | CpcCrtcCountingTests |
| `devices/video/crt_monitor/tests/crt_monitor_tests.cpp` | CpcScreenTests (the monitor alone) |
| `cores/amstradcpc/tests/cpc_boot_tests.cpp` | CpcBootTests, Cpc664Tests |
| `cpc_asic_tests.cpp` | CpcAsicTests, CpcGateArrayTests, CpcGateArrayInterruptTests |
| `cpc_ppi_tests.cpp` | CpcPpiTests |
| `cpc_psg_reset_tests.cpp` | CpcPsgTests, CpcResetTests |
| `cpc_cartridge_tests.cpp` | CpcCartridgeTests |
| `cpc_media_tests.cpp` | CpcSnapshotTests, CpcMemoryExpansionTests, CpcKeyboardTests |
| `cpc_disc_tests.cpp` | CpcAmsdosFileTests, CpcDiskTests |
| `cpc_disc_read_tests.cpp` | CpcDiskReadTests, CpcPinballDreamsTests |
| `cpc_drive_tests.cpp` | CpcSecondDriveTests, CpcDiskWriteTests |
| `cpc_tape_tests.cpp` | CpcTapeTests |
| `cpc_peripheral_tests.cpp` | CpcSpeechTests, CpcPrinterDacTests, CpcM4Tests |
| `cpc_lightgun_tests.cpp` | CpcLightPhazerTests |
| `cpc_timing_tests.cpp` | CpcInstructionTimingTests |
| `cpc_screen_tests.cpp` | CpcScreenTests (the machine's picture) |
| `cpc_misc_tests.cpp` | CpcRoudoudouTests, CpcWavTapeTests, Cpc664Tests (the rest) |
| `cpc_tape_tests.cpp` | one local BASIC tape SAVE/LOAD round-trip (`SAVE"T"` / `LOAD"T"`, CPC 464) |

Not ported:
- the Shaker suites (CpcShakerTests, CpcShakerSweepTests);
- the diagnostic sweeps, probes and dumps (CpcMediaSweepTests, CpcProtectionSurveyTests,
  CpcTapeTraceTests, CpcCartridgeDump, CpcSnaExportProbe);
- CpcCartridgeGamedbTests, CpcRoutingTests and CpcDskIdentifierTests, which test BizHawk's game
  database and file routing, which Vitrine doesn't have;
- CpcFluxStreamTests, whose flux-stream loading is covered by the shared floppy tests.

Changes from CPCHawk's tests:
- M4 save RAM became the disc image's own writes.
- Drive B has its own queue.
- The light gun's Magnum and Gun tests set the gun on the machine directly.

**Speedlock 1989 discs** (2026-10-18): Chase HQ's CT Raw dump loads, after two fixes (the backport log has
the detail): READ DELETED DATA reads on through normal sectors to EOT, setting CM, which the protection's
next stage depends on; and the CT Raw importer pairs its revolutions' sync marks by content, so a stray
sync no longer makes an ID field weak.

## 7. Notes

- ~~**Speed.**~~ (2026-10-18) Profiled (gprof, Linux GCC release, 1,500 frames): the CRT monitor's
  `video_clock`, called for each of the 320,000 16 MHz pixels a frame, was 42% of the time; the Z80
  10%, the Gate Array's `output_byte` 8%, the CRTC 2%. The monitor now takes most pixels by an inline
  fast path: after each full pixel it works out how many can follow that change nothing but the
  beam's place (no sync edge, none held, no light gun, short of the half line, the line's end, the
  frame's escape or free-run, and the next scanline). About 205 fps headless against 130, with every
  digest bit-identical (BASIC, Shaker 27, a commercial disc, the GT65, a Plus cartridge).
  **Checked 2026-10-31** (Linux GCC release, 1,500 frames, three runs back to back, the machine otherwise busy):
  the build of 2026-10-18 (9d25bee) runs at 142-159 fps, today's at 136-151, about 5% slower, with the same
  video and audio digests. Small enough to leave for now; MSVC's release build runs at about 100-130.
- ~~The CPC keyboard look~~ (2026-10-18): checked by eye. The 6128 and the Plus range draw grey keys
  with darker word keys; the 464 charcoal keys with green word keys and a blue keypad, ENTER and
  RETURN; the 664 light keys with pale blue word keys and blue cursor keys (shapes `cpc`, `cpc464`,
  `cpc664`; a key's third colour is `KeyCap::accent`). The 464 and 664 use the 6128's layout.

## Open items

In the issue tracker, under [`core: amstradcpc`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+amstradcpc%22).

## 8. The KC compact

Mikroelektronik Mühlhausen's CPC of 1989, the GDR's own. No Gate Array could be had, so TTL parts, a colour ROM and a
U82536 (Zilog's Z8536 CIO) do its work round a U 880 (Z80), a CM 607 or HD6845 CRTC, a KP580BB55 (8255) and an
AY-3-8912.

**Sources:** the circuit diagram (5KCP 89 0200 Sp, sheets 1 to 3), the "KC compact Systemhandbuch", the "KC compact-Floppy
Systemhandbuch", Kevin Thacker's page on CPCWiki, and Zilog's Z8536 data sheet. MAME was read for its ROM set and its
keyboard only: it runs the machine with a CPC's gate array.

**What is the same:** the 4 MHz clock and its waits (the handbook: /WAIT low for three cycles of four, so every
instruction takes whole microseconds), the CRTC's addressing, BASIC 1.1 to the byte, the 8255, the sound chip.

**What differs, and is modelled:**
- **Interrupts** (`kc_compact.h`). Counter/timer 3 of the CIO counts the ends of HSYNC and pulses every 26; a flip-flop
  halves that; each second pulse asks for the interrupt. VSYNC's first HSYNC end reloads the counter, its second clears
  the flip-flop. That gives the CPC's six interrupts a frame at the same lines. An acknowledge clears the flip-flop, as
  it clears bit 5 of the CPC's counter: 26 lines or more late, and the next comes 26 later.
- **Bit 4 of the mode register** clears the flip-flop only: not the 26 lines beneath it, nor a request already made. And
  clearing it while set makes a request, because its /Q clocks the request flip-flop. The handbook says it restarts the 52
  lines, and Kevin Thacker that it withdraws the request. The diagram shows neither, and the diagram is followed.
- **The CIO is programmable.** A program can have the counter count anything, or its own clock.
- **The mode** is taken at HSYNC's start, not two microseconds in. **Mode 3** stops the shift clock: the line shows the
  last colour that was in the register.
- **The colours** come from the ROM's two bits a gun, summed through equal resistors: 27 colours at 0, half and full.
  A reset does not clear them. The snow seen on the real machine as the border changes is not modelled.
- **Blanking** follows the CRTC's own VSYNC. The composite sync is the CPC's here: the diagram's VSYNC pulse is a
  monostable's, longer than the CPC's four lines, which a monitor does not show.
- **Port B of the 8255** reads its straps as &1A (the CPC's &1E), with /EXP high.
- **The printer port** is the CIO's port A, with the cassette output as its eighth data line.
- **The keyboard** has F0 to F4, but no F5 to F9.

**The floppy unit** ("KC compact floppy unit", on unless the bare preset is chosen) has a U8272 at the CPC's addresses,
5.25-inch drives of 80 tracks and two sides, 64K more RAM banked as the 6128's is, and an 8K BASDOS ROM as ROM 7. That ROM
is not in any set we have. AMSDOS, which BASDOS copies, stands in for it: it reads the 40-track disks the machine's
software is found on, but not BASDOS's 80-track format or MicroDOS's disks. RAM configuration 3 is "reserved" in the
handbook, and does as on a 6128 here.

**Its software** is on TOSEC's disks and single files (local, `tests/data/local/clones/kccompact/`): `CAT`, then
`RUN"name`. A tape loads with `|TAPE`, then `RUN"`, or `RUN"` alone without the floppy unit.

## 9. The Aleste 520EX

Patisonic's CPC 6128 of 1993, from Omsk: a TTL machine sold as a board and PROMs, a few dozen made. It starts MSX-DOS from
a 3.5-inch disk; with SHIFT held through the reset it is a CPC 6128 with Amstrad's own BASIC.

**Sources:** the makers' manual, "Programming" and circuit description, their listings of the PROMs, and the redrawn
circuit board, all in the Aleste-520EX repository of LasDesu (no licence: read for its facts, nothing copied). They settle
what MAME's driver leaves open. The machine has no V9938: the "MSX" in it is MSX-DOS, on a BIOS of its own.

**What is modelled** (`aleste.{h,cpp}` and `gate_array.cpp`):
- **The extend port**, &FABF: bit 0 HIGHTY, 1 HIGHTX, 2 MAPMOD, 3 the picture on, 4 the timer's select, 5 the clock's.
- **Two crystals.** HIGHTX changes the whole of the video logic and the CPU from 16 MHz to 13.333 MHz: the CPU runs at
  3.333 MHz with /WAIT let go every second clock, the CRTC at 1.667 MHz, the PSG at 833 kHz. The disk controller keeps
  the 16 MHz one.
- **The two finer modes**, 320 x 200 in 16 colours and 640 x 200 in 4, are the mode register's 3 and 1 with HIGHTX set.
  Two bytes a character of eight pixels, from 32K: the CRTC's MA10 is the RAM's A14. They are 48 us wide and lie to
  the right of the CPC's picture, so the visible picture is 32 pixels wider here.
- **HIGHTY** changes over A11 and A14 for the CPU in pages 0 to 3, which gives the makers' order of lines.
- **The mapper:** four registers of 32 pages at &7Cxx to &7Fxx, readable by any IN with A15 low. With MAPMOD off they
  are one, the 6128's RAM configuration with two more banks.
- **64 colours** in MSX-DOS, the CPC's 27 otherwise, through the RFCOLDAT PROM.
- **The mode register acts at once**, not at HSYNC, and its bits 4 and 5 are keyboard lamps: bit 4 does not restart the
  interrupt counter as a CPC's does.
- **The timer's band:** channel 2 of the 8253 counts lines from the CRTC's cursor, and while it runs the two- and
  four-colour modes use the next set of colours (the Power Writer's lines of status).
- **The clock** (an MC146818) starts at 14 October 1993, 0:00, in every session, as with a flat battery: SETUP's settings
  last as long as the machine is on.
- **The disk controller's READY** is the motor's latch, not the drive's own line.
- **The disk controller's INT** is bit 1 of the 8255's port B, which on a CPC is a strap of the maker's name.
- **The printer** is on the PSG's port B, its strobe on port C bit 4.
- **The keyboard** has an eleventh line: F1 to F5, HELP, INS, and the hard sign.

**Not modelled:** the serial port and its mouse, and the outside "Magic Sound" board. The cassette's motor line does not
exist on the board: here the deck still follows port C bit 4, as on a CPC, which is where the OS puts it.

**Its disks:** MSX-DOS's are 720K, raw sectors in `.dsk` files or any other format we read. CPC disks go in the same drive. Loaded by
itself, a disk with COMMAND.COM is left to the machine; for any other, and for a tape, Vitrine holds SHIFT and types BASIC's
command (seen: Pinball Dreams from disk, Stardust from tape).
**Start-up keys:** SHIFT for BASIC, CTRL for SETUP, ESC to start from drive A whatever SETUP says.
