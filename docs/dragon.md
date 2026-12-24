<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Dragon core: the Dragon 32 and 64, the Tandy Color Computers 2 and 3, and their relatives

Core id `dragon`, in `src/cores/dragon/`. Built overnight on 2026-12-11/12. Launcher maker: Dragon Data.

## 1. Status

**Working:**
- **The Color Computer 3** (1986, NTSC and PAL): the GIME (`src/devices/video/gime/`, a shared device) with its
  memory manager, palette, native graphics and text and the older chips' modes; Super Extended BASIC boots to `OK`
  on both models and takes typing, Disk BASIC lists real RS-DOS disks (the Color Computer Archive's games), and the
  machines replay deterministically (§6).
- **Every model boots:** the Dragon 32 (32K), the Dragon 64 (64K; its 32K-mode BASIC at power-on, its 64K-mode BASIC
  on `EXEC`) and the Tandy Color Computer 2 (64K, NTSC, Extended Color BASIC), each with or without its disk
  cartridge (DragonDOS 1.0 or SuperDOS E6 on a Dragon, Disk BASIC 1.1/RS-DOS on the CoCo).
- **The 6809E** (`devices/cpu/m6809`), cycle by cycle, ported from XRoar: passes Martin Åkesson's MC6809 integration
  suite and the data sheet's cycle counts; the undocumented opcodes as measured on the chip.
- **The SAM** (`devices/logic/mc6883`): decode, both map types, the three rates (POKE 65495 and 65497) with their
  interleave against the VDG, the video counter and its divider glitches.
- **The VDG** (`devices/video/mc6847`): every text, semigraphics and graphics mode, mode changes mid-line, CSS; on a
  Dragon the PAL circuit's 50 inserted lines (312 a frame, 49.97 Hz; the Dragon 64's HS inhibited during them).
- **The PIAs** (`devices/io/mc6821/pia6821`, the full chip), the keyboard matrix with ghosting (the CoCo's own
  wiring), two joysticks through the DAC comparator (switched or analogue), the 6-bit DAC, the single-bit sound and
  the multiplexer at XRoar's measured levels, a Centronics printer (Dragons), the Dragon 64's ACIA (registers).
- **Media:** CAS and WAV/CSW tapes with the motor relay; VDK and JVC/DSK disks through DragonDOS (WD2797) and RS-DOS
  (WD1793, DRQ halting the CPU); ROM cartridges (DGN/ROM/CCC, 4-16K) that start themselves.
- **The picture:** clean (the Dragon 64's measured palette, or the data sheet's), or through the modulator to a TV
  (a composite PAL decode on a Dragon; on the CoCo an NTSC decode that makes its artefact colours, either phase).
- **The debugger's services:** memory domains (RAM, the system bus, the BASIC ROM), registers (and the SAM's),
  the disassembler, the tracer and exec/step/port hooks. Savestates; determinism (save at N/2, replay) on all three.
- **The launcher:** maker, description, the three models' photographs (Commons), the TV bezel.

**Measured:** 25 core tests (local media and firmware; they skip without), 8 device test files (in the repository:
the 6809, the SAM, the VDG, the PIA, the GIME); 37 of 42 surveyed TOSEC tapes reach their title (§9.1); see §9.

## 2. The machines

| | Dragon 32 | Dragon 64 | Tandy Color Computer 2 |
|---|---|---|---|
| Made | 1982, Dragon Data, Port Talbot | 1983 | 1983, Tandy (the CoCo 1: 1980) |
| CPU | MC6809E, 0.89 MHz (1.78 in the SAM's fast modes) | same | same, from 14.31818 MHz |
| RAM | 32K (4532s) | 64K (4164s); TY = 1 maps all 64K | 64K (PIA0 PB6 linked to PIA1 PB2) |
| ROM | 16K Microsoft Extended Color BASIC (Dragon Data's) | two 16K BASICs, PIA1 PB2 selecting | Color BASIC 1.2 (&A000) + Extended BASIC 1.1 (&8000) |
| Video | MC6847, PAL: 14.218 MHz crystal, a circuit inserts 25 lines twice a frame | same, HS inhibited in them | MC6847, NTSC, 262 lines, 59.92 Hz |
| Sound | 6-bit DAC (PIA1 PA2-7), single bit (PIA1 PB1), 4-way mux (DAC, tape, cartridge) | same | same |
| Ports | cassette (motor on PIA1 CA2), 2 joysticks, Centronics, cartridge | + 6551 ACIA (RS-232) | cassette, 2 joysticks, RS-232 (bit-banged on PIA1 PA1), cartridge |

## 3. References and their licences

- **XRoar** by Ciaran Anscomb, www.6809.org.uk/xroar, **GPL-3.0-or-later**: the most accurate Dragon/CoCo
  emulator, and the source of the 6809, SAM, VDG and PIA ports and of the machine's wiring, the PAL circuit, the
  sound levels, the palette, DragonDOS's and RS-DOS's cartridges, the CAS timings and the disk image layouts.
  Cloned from www.6809.org.uk/git/xroar.git (0b5fe36a, 2026-12-07) into `G:\Repos\vitrine-wt\tools\dragon\xroar`
  (reference only). Every ported file carries XRoar's notice and a `Derived from:` line (THIRD-PARTY-NOTICES).
- **mc6809-core** by Martin Åkesson (Apache-2.0): its integration test suite, vendored as test data.
- MAME's dragon/coco drivers (BSD-3-Clause, Nathan Woods and others): the facts of the relatives in section 11 (the
  200-E's character ROM, the CP 400 Color II's keys, the Micro-SEP's memory map); its ROM set confirmed the firmware's
  SHA-1s.
- Stewart Orchard's timing test (tmgtest 1.3), which XRoar passes, is not public (the World of Dragon thread asking
  for it, 2023, has no attachment); not run.

## 4. Firmware (local only, never committed)

In `tests/data/local/firmware/dragon/`, under MAME's names:

| id | file | SHA-1 | source |
|---|---|---|---|
| `dragon.d32` | d32.rom | f2dab125673e653995a83bf6b793e3390ec7f65a | TOSEC "Dragon Data Dragon (2012-04-23)": Dragon 32 BIOS (1982); MAME dragon32 matches |
| `dragon.d64_1` | d64_1.rom | f119506eaa3b4b70b9aa0dd83761e8cbe043d042 | TOSEC: Dragon 64 BIOS (1983) [24Kb RAM] (the 32K mode) |
| `dragon.d64_2` | d64_2.rom | e3c8986bb1d44269c4587b04f1ca27a70b0aaa2e | TOSEC: Dragon 64 BIOS (1983) [48Kb RAM] (the 64K mode) |
| `dragon.dragondos` | ddos10.rom | a8918c71d319237c1e3155bb38620acb114a80bc | TOSEC: Dragon DOS ROM (1982); MAME dragon32 matches |
| `dragon.superdos` | sdose6.rom | ef157016386ed463374de6bac84d1f8ce654ed80 | TOSEC Operating Systems: Super DOS E6 (its .dgn's 16-byte header removed) |
| `coco.bas12` | bas12.rom | 0f14dc46c647510eb0b7bd3f53e33da07907d04f | archive.org "MAME 0.278 ROMs (non-merged)": coco.zip |
| `coco.extbas11` | extbas11.rom | ad927fb4f30746d820cb8b860ebb585e7f095dea | same |
| `coco.disk11` | disk11.rom | 10bdc5aa2d7d7f205f67b47b19003a4bd89defd1 | same |

No redistributable replacement exists (the Dragon's BASIC is Microsoft's), so nothing ships in `firmware/`.

## 5. Design

- **One clock:** ticks of the machine's crystal (14.218 MHz on a PAL Dragon, 14.31818 MHz on the CoCo), XRoar's
  timebase. The SAM gives each CPU cycle's length in ticks (16 slow, 8 fast, with the transitions); the VDG's
  timing is in ticks (912 a line). A Dragon's frame is 312 lines (the VDG's 262 and the PAL circuit's 50) =
  284544 ticks, **49.97 Hz**; the CoCo's 262 lines = 238944 ticks, **59.92 Hz**.
- **The CPU drives time.** Each bus cycle goes through `Machine::cpu_cycle`: the SAM decodes it, time advances by
  its ticks (running the events due: the VDG's HS edges, the PAL circuit's lines, the PIAs' delayed IRQs and
  strobes, the printer's ACK), IRQ and FIRQ are sampled from the PIAs, then the data moves (XRoar's order: the
  clock first). A disk cartridge's FDC is clocked by the same ticks.
- **The VDG renders lazily:** up to "now" before a mode bit or the SAM's display base changes, and at each line's
  end; it fetches through the SAM's video counter, so SAM mode glitches show as they do.
- **The PAL circuit** (XRoar's vdg_pal): lines counted from FS; at 262 (as FS rises) and 254 the VDG is stopped for
  25 lines, black (open question 14). The picture kept is 720 x 280 half-pixels: from line 25 (the first 25 fall in
  the TV's blanking) the top border's 38 lines, the 192 of the picture, the bottom border's 24 and the 25 inserted
  lines. Aspect: 14.218 MHz half-pixels against PAL's 14.75 MHz square ones, 747 x 560. The CoCo: 720 x 240 (24
  lines of border above and below), 617 x 480.
- **No virtual calls per cycle:** the CPU and VDG are templates over their links; the rest are concrete members.
- A frame ends at the field sync (FS rising), at an instruction boundary.
- **Tapes:** the deck is read when the ROM reads PIA1 PA0 (exactly, at that tick), and into the sound mux once a
  line. CAS files keep only a few bytes of the leader a real tape has where CSAVE started the motor; the loading
  ROM's motor delay then passed the leader by (`?IO ERROR`). The reader makes the leader up to 256 bytes before a
  namefile block, the block after it and the first block after an end-of-file block, and finds blocks that follow
  another with no leader at all (Brock's Kingdom's second file). XRoar instead skips the ROM's delay on a short
  leader. CSAVE records through the DAC onto the tape (RECORD held through the motor's stops), written back as CSW.
- **Cartridges:** a cartridge in or out builds the machine anew and powers it on (a cartridge goes in with the power
  off); the tape and disks stay. An autostart cartridge's CART (tied to Q on the board) toggles once a line, so
  FIRQ comes as the ROM enables it.
- **The CoCo** shares everything (XRoar's coco.c): its keys' rows are the Dragon's rotated by two, PIA0 PB6 and PIA1
  PB2 are linked (64K), no Centronics port. RS-DOS's cartridge (XRoar's rsdos.c): its latch at &FF40 (drive 1-3 and
  4, motor, density, side, HALT enable), a WD1793 at &FF48 (the shared WD1772 in its new 1793 mode), DRQ low halting
  the CPU while HALT is enabled, INTRQ the NMI.

## 6. Controls

Every key by its legend (`Key A`... `Key ENTER`, `Key CLEAR`, `Key BREAK`, `Key Up`/`Down`/`Left`/`Right`,
`Key SHIFT`, `Key At`, `Key Colon`, `Key SemiColon`, `Key Comma`, `Key Minus`, `Key Period`, `Key Slash`), the two
joysticks (`P1` the right-hand port, `P2` the left: Up/Down/Left/Right/Fire, each direction driving the pot to its
end, and `P1 X`/`P1 Y` axes for an analogue stick), `Reset` (the reset button: a warm start), `Power`, and the
cassette keys. Lag = the keyboard was not scanned this frame. The on-screen keyboard is the Dragon's layout (shape
`dragon`, drawn as plain keys).

## 7. Settings

Sync: `model` (Dragon32, Dragon64, CoCo, CoCo3, CoCo3PAL, and the relatives of section 11), `dos` (DragonDOS, SuperDOS, RSDOS, None; per model: DragonDOS on a Dragon,
RSDOS on the CoCo, as XRoar fits one; a Dragon given RSDOS takes DragonDOS and the other way round), `auto_tape`,
`printer`. Cosmetic: `volume`, `palette` (the Dragon 64's measured colours, or the data sheet's), `signal` (Auto:
a Dragon clean, the CoCo composite; Clean; Composite), `artefact` (the CoCo's phase: KBRW, XRoar's default, or KRBW).

## 8. Media

- **Tape** (`.cas`, `.wav`, `.csw`): the deck follows the motor relay (`auto_tape`). CAS blocks are named from their
  namefile blocks, checksums checked.
- **Cartridge** (`.rom`, `.ccc`, `.dgn`, `.bin`): 4K to 16K (16K and the 16 bytes of a DGN header), autostarting.
- **Disks** (with a disk cartridge): two drives, `.vdk`, `.dsk`/`.jvc` (and the flux formats) through
  `devices/storage/floppy/formats/jvc_vdk`; written back as VDK or JVC (decision 20).
- Not yet: PAK snapshots (PC-Dragon's; their format isn't documented anywhere found), Delta DOS's hardware (its
  cartridge starts but its controller isn't modelled), a fourth drive.

## 9. Tests and results

Core (`src/cores/dragon/tests`, local firmware and media; they skip without):
- `dragon_boot_tests.cpp`: each model boots to its banner (Dragon 32/64, with and without DragonDOS); BASIC takes
  `PRINT 6*7`; the Dragon 64 enters its 64K BASIC on EXEC; determinism (verify_determinism, 200 frames) on the
  Dragon 32, the Dragon 64 with DragonDOS and the CoCo with RS-DOS; DragonDOS turns its motor off when idle; the
  debugger's services; `POKE 65495,0` runs BASIC more than half as fast again (the SAM's rate).
- `dragon_media_tests.cpp`: Chuckie Egg loads with CLOADM (the motor relay starting the deck); a state saved
  mid-load replays it exactly (video, audio and the final state); DragonDOS lists Dungeon Raid's VDK and runs it; a
  cartridge (6809 Editor Assembler) starts itself and ejecting it brings DragonDOS back; the printer prints
  `PRINT #-2`; the CoCo boots Disk Extended Color BASIC and RS-DOS lists Canyon Climber's disk; a CoCo ROM pack
  (Downland) starts itself in PMODE 4; CSAVE records onto a blank tape and CLOAD reads the program back.

Devices: `m6809_tests` (the mc6809-core suite: **all 25 routines pass**; 52 cycle counts; interrupts; SYNC; the
undocumented opcodes; the disassembler), `mc6883_tests`, `mc6847_tests`, `pia6821_tests`, `jvc_vdk_tests`,
`cas_tests`, and the WD1772's own (unchanged, passing with the 1793 mode added).

Software tried by hand (vitrine-cli and a Lua script): Chuckie Egg, Dungeon Raid, the 6809 Editor Assembler, Edit+
and Delta System cartridges; on the CoCo Downland (its artefact colours: &55 shows red in KRBW, blue in KBRW),
Canyon Climber (RS-DOS) and Donkey King (tape). The TOSEC tape survey is in §9.1.

Speed (release, the machine shared with three other builds): a Dragon 32 runs about 640 frames a second (12.8 times
real time), the same with DragonDOS (the idle FDC is clocked in batches; every cycle cost a sixth); the CoCo's composite decode costs about 10 ms a
frame (80 frames a second).

### 9.1 The tape survey

Every 13th tape of TOSEC's 536 Dragon games (42), loaded by `tools/dragon/survey.py` (in the night's scratch tools)
through vitrine-cli with a Lua script: `CLOADM:EXEC` for a machine-code tape, `CLOAD` then `RUN` for BASIC, on a
Dragon 32 without a disk cartridge, and a screenshot well after loading. After the CAS fixes (leaders made up,
leaderless blocks found):

- **37 reach their title, menu or first screen:** 3D Lunattack, Alcatraz, B.C. Bill, Black Sanctum, Brock's
  Kingdom (a BASIC loader then two CLOADMs), Catalyst, The Chocolate Factory, Color Space War, Crazy Foota 2,
  Cuthbert in the Mine, Desperado Dan, Dragon Darts, Dream Machine, Escape, Flag!, The Fruity Machine, Grid Runner,
  Hornets, Interplanetary Trader, Mansion of Doom, Moon Cresta, Mystery of the Java Star, Number Puzzler,
  Pettigrew's Diary, Pyradventure, The Ring of Darkness, Shape Up, Slide, Space Monopoly, Sporting Decathlon, Supa
  Nova, Taskship, Trun, Waxworks, Wizard War, Zorakk the Conqueror, and Komet Kaze (its title in high-resolution
  stripes: an NTSC artefact-colour picture, which a PAL Dragon shows as stripes).
- **The harness's own failures (3):** Lost in Space (RUN typed while it still loaded), Trace Race (a BASIC tape
  with no namefile the script recognised, given CLOADM: ?FM ERROR), Jump Jet (still loading its subroutines at the
  screenshot).
- **Open (2):** Gis-A-Job stops in its OASIS BASIC runtime ("EXECUTION ERROR A, CURRENT LINE IS 3"); Scarfman
  loads (its namefile found) and then stays on the search screen. Neither is understood yet.

Before the fixes, 8 of the 42 failed with ?IO ERROR (short leaders, and Brock's Kingdom's leaderless blocks).

## 10. Open items

- Stewart Orchard's tmgtest and the VDG/SAM glitch tests: not public; ask the Dragon community.
- PAK snapshots; Delta DOS's controller; a third and fourth drive (the WD1772 model has two).
- ~~Accelerated tape loading~~ **Done 2026-12-12:** the sync setting "Accelerate loaders" (on, as on the other
  cores). On entry to BASIC's BITIN and CBIN (known by their bytes wherever they are: the Dragon 32's and the 32K
  mode's at &BDA5/&BDAD, the Dragon 64's 64K mode's at &BCAA/&BCB2, Color BASIC 1.0-1.2's at &A755/&A749), the routine runs outside the CPU as XRoar's fast loading does: the
  pulse-width count in the same direct-page bytes, A, B and the flags as the ROM leaves them, the tape moved on by the
  cycles the routine would take (16 ticks each), then the ROM's RTS; the machine's clock stands still. Only with
  interrupts masked, as the ROM reads tape. Leader sync and the motor delay still run in the ROM. Chuckie Egg's
  CLOADM takes 98 frames against 4,601, and memory is byte-for-byte the real-time load's (test "Dragon: loader
  acceleration loads a tape the same, sooner"; the 64K mode: "the Dragon 64's 64K-mode BASIC loads tapes
  accelerated too").
- The CoCo's RS-232 (bit-banged; XRoar traps the ROM's print routine for its printer), the Color Computer 1 and 2B
  (the 6847T1), PAL CoCos.
- The Dragon 64's ACIA is registers only: nothing sent or received.
- The cartridge port's sound (the mux's cartridge input) is silent: no sound cartridge is modelled.
- Open questions 13-15 ([open-questions.md](open-questions.md)).

## 6. The Tandy Color Computer 3

### 6.1 The machines

| | Color Computer 3 (NTSC) | Color Computer 3 (PAL) |
|---|---|---|
| Made | 1986, Tandy | 1986, Tandy (Europe) |
| CPU | MC6809E, 0.895 MHz (1.79 MHz in the SAM's fast modes) from a 28.636363 MHz crystal | same, from 28.475 MHz |
| RAM | 128K (default) or 512K, the GIME's MMU mapping it in 8K blocks | same |
| ROM | 32K Super Extended BASIC (Color BASIC, Extended BASIC and the GIME's start-up code) at the MMU's blocks 56-63 | same (its own ROM) |
| Video | the GIME (TCC1014): 640x192/200/225 graphics in 2, 4 or 16 colours, 32/40/64/80-column text with attributes, the MC6847's modes for CoCo 1/2 software, a 16-entry palette; NTSC, 263 lines, 59.69 Hz | same at 312 lines, 50.04 Hz |
| Sound | the CoCo's: the 6-bit DAC (PIA1 PA2-7), the single-bit sound (PB1), the multiplexer | same |
| Keyboard | the CoCo 2's plus Ctrl, Alt, F1 and F2 (the matrix's row 6, columns 3-6) | same |
| Ports | cassette, two joysticks, RS-232 (bit-banged), cartridge (the disk controller) | same |

### 6.2 The GIME, as emulated

`src/devices/video/gime/` is a new shared device, a port of MAME's (BSD-3-Clause; `README.md` there has the
sources), with these parts:

- **The MMU** (&FFA0-&FFAF, MMUEN &FF90 bit 6, TR &FF91 bit 0): eight 8K task registers in two sets over 128K or
  512K; blocks 56-63 are the ROM, &FF90's MC1-0 decide where a cartridge's ROM takes the ROM's place, and MC3
  (&FF90 bit 3) makes &FE00-&FEFF the constant RAM page. The 6809 never sees the MMU directly: the machine asks the
  GIME for the byte each cycle's address reaches.
- **The registers** &FF90-&FF9F: the initialization registers, the timer's reload and its two rates (63.5 us and
  279 ns, reloaded with the value plus two as the 1986 chip does), the IRQ and FIRQ enables and pending flags, BP
  and LPR, LPF/HIRES/CRES, the border colour, the vertical scroll and offset, and the screen's start address.
- **The palette** &FFB0-&FFBF: sixteen six-bit entries, four levels a channel; the colour numbers the video uses
  are these values, mapped to RGB as MAME maps them (0x00/0x55/0xAA/0xFF a channel). The composite decode's luma
  and colour differences come from the same levels.
- **The SAM-compatible half** (&FFC0-&FFDF): `devices/logic/mc6883` does the work (the same bit layout), giving the
  CPU's cycle lengths and the VDG's address counters, so the CoCo 1/2's software runs in the GIME's COCO mode
  (its 32-byte and 16-byte rows, the MC6847's alpha, SG4, CG and RG modes, the same glyphs).
- **Native video**: text of 32, 40, 64 or 80 columns with or without the per-character attributes (a foreground and
  a background from eight colours, blink, underline), and graphics of 16, 20, 32, 40, 64, 80, 128 or 160 bytes a
  row in 2, 4 or 16 colours, 512 or 640 pixels wide and 192, 200 or 225 lines. The machine keeps 720 pixels a line
  and 240 lines (the top border's 24, the body's 192, the bottom border's 24), so the border shows.
- **Interrupts** to the 6809's IRQ and FIRQ beside the PIAs': the GIME's timer, vertical border, horizontal border
  and the two interrupt registers.
- **The character generator**: the GIME's own ROM is a die dump (MAME's `gime_charset.bin`) that is not part of the
  CoCo 3's firmware and that this repository cannot carry. The device's table therefore holds the MC6847's own
  shapes for &20-&5F (exact), Vitrine's drawings of the lower case for &60-&7F, and blanks for &00-&1F.

### 6.3 Firmware (local only, never committed)

In `tests/data/local/firmware/coco3/`:

| id | file | SHA-1 | source |
|---|---|---|---|
| `coco3.coco3` | coco3.rom | e0d82953fb6fd03768604933df1ce8bc51fc427d | MAME's coco3.zip (the NTSC 32K Super Extended BASIC) |
| `coco3.coco3p` | coco3p.rom | 631e383068b1f52a8f419f4114b69501b21cf379 | MAME's coco3p.zip (the PAL one) |

Disk BASIC is the existing `coco.disk11` (`tests/data/local/firmware/dragon/disk11.rom`) in the cartridge slot, as
on the CoCo 2.

### 6.4 Controls

The CoCo 2's keyboard plus **Key CTRL**, **Key ALT**, **Key F1** and **Key F2** (added after the others: the
existing controls never move), and the on-screen keyboard's `.osk.coco3` style (grey keys on the light grey case;
`kKeySizes`'s `coco3`). By default Ctrl and Alt are on the PC's left Ctrl and Alt; F1 and F2 are left unbound
because F1/F2 are the host's hotkeys (a user binding them gives up the speed keys for that session).

### 6.5 Settings

| setting | kind | values |
|---|---|---|
| `model` | sync | `CoCo3` (NTSC, 59.69 Hz), `CoCo3PAL` (50.04 Hz) |
| `ram` | sync | `128K` (default) or `512K` |
| `dos` | sync | RS-DOS (the default for the CoCo 3), or none; a ROM cartridge takes the DOS cartridge's place |
| `signal` | settings | Auto (a CoCo 3 is RGB), `RGB` (a CM-8 monitor), `Clean`, `Composite` (a TV's decoder) |

The launcher draws the Tandy CM-8 monitor's bezel for a CoCo 3 on RGB and a TV for the composite picture
(`src/frontend/bezel.h`'s `cm8`).

### 6.6 Media

Cartridges, cassettes and RS-DOS disks as on the CoCo 2 (the same slots, the same formats, the same disk
controller). The local set (`tests/data/local/coco3/`) holds 316 CoCo 3 games from the Color Computer Archive (zips
of `.dsk` images), Sierra's OS-9 adventures and the games patched for the CoCo 3; the TOSEC CoCo 1/2 set
(`tests/data/local/coco/`) runs in the GIME's compatibility mode.

### 6.7 Tests and results

`src/cores/dragon/tests/coco3_tests.cpp`: both models boot to `EXTENDED COLOR BASIC 2.0` and `OK`; `PRINT 6*7`
answers `42` typed through the controller; the 512K model boots and its RAM domain is 512K; both models replay
deterministically from a savestate. `coco3_media_tests.cpp`: Disk BASIC boots, RS-DOS lists a CoCo 3 game disk
(Arkanoid), the loader's menu runs, a machine-language file loads into RAM, and a CoCo 1/2 game's disk lists and
loads. `src/devices/video/gime/tests/gime_tests.cpp` has nine cases on the chip itself. All of the dragon core's
25 cases pass (1000 assertions) in the debug build.

### 6.8 Open items

- **Games run** (2026-12-13, after the review's fixes): Asteroids (Glen Hewlett's 512K transcode) loads, decompresses
  and plays its attract mode in the GIME's graphics; Pacdude Monster Maze (512K) loads to its first question; Canyon
  Climber (a CoCo 1/2 game) plays in the VDG-compatible modes. Earlier tests used `RUNM`, which RS-DOS reads as `RUN`
  (`?UL ERROR`): a machine-language program is `LOADM"NAME":EXEC`. Still open: **Lode Runner Beta 4.1** (Mark
  McDougall) stops after its `EXEC` with BASIC's screen still showing, cause not found; Glen Hewlett's Pac-Man
  transcode asks for the arcade's `PACMAN.5E` on its disk, by design.
- **Mid-line raster effects**: the GIME's registers are latched when a line starts, so a palette, scroll,
  resolution or border change made mid-line takes effect on the next line (MAME models the line itself).
- **Interlaced modes** (CRES 3) are drawn as CRES 2; the 2-8 MB upgrade's &FF9B bank register is not modelled;
  MOCH (monochrome composite) and BPI (the composite phase) are recorded but not applied; the "infinite" field
  (&FF99 LPF 2) is drawn as 192 lines.
- **The character generator's lower case and &00-&1F** are Vitrine's, not the chip's (see §6.2).
- **OS-9 Level 2** has no system disk in the local set: a test for it would skip. The Sierra adventures are OS-9
  data disks, so they cannot be booted without one.
- The GIME's external interrupt inputs (EI0-EI2) are not connected: the CoCo 3 wires the keyboard to PIA0 and the
  cartridge's NMI straight to the CPU.

### 6.9 Decisions

1. **The GIME is a class, not a template**: it has no per-cycle host callbacks. The machine runs its events and
   reads its outputs (HS, FS, interrupts, the picture), and hands it the RAM, ROM and cartridge pointers once.
2. **The SAM's model does the SAM-compatible half** (`devices/logic/mc6883`): its register layout, its cycle
   lengths and its VDG counters are the chip's own, and the GIME only adds what it changes.
3. **One picture a line**: the device records each line when it starts (its mode, palette, border and data) and
   keeps 720x240 pixels, the machine's `VideoView` showing them at 617 or 746 square pixels wide.
4. **The VDG-compatible modes use the CoCo 3's own palette registers and the VDG's wiring** (corrected at review,
   2026-12-13): text takes registers 12/13 (14/15 with CSS), resolution graphics 8/9 (10/11), colour graphics 0-3
   (4-7) (*Super Extended Basic Unravelled II*, figure 13; the ROM's defaults at IM.PALET, &E678, make text black on
   green); bit 6 is INV as on the CoCo 1 and 2 (MAME's `coco_vdg`), so BASIC's &40-&7F text is dark on the bright
   field; and the six-bit VDG code picks the glyph (&00-&1F '@' to the arrows). The Dragon and CoCo 2's VDG wiring
   (INV from D6) is unchanged: it was right. The picture's colour tables are indexed by the colour value a palette
   register holds, never by the register's number. The VDG does not run on a CoCo 3: before this its field sync
   ended every frame a second time and doubled PIA0's field interrupts, so a frame was half a field (half the
   audio, a dump dropping half its frames). `CoCo 3: BASIC's screen is black on green, a field a frame` guards all
   of it.
5. **The FDC's index interrupt ends with the next command** (`devices/storage/floppy/controllers/wd1772`): a Force
   Interrupt's "interrupt on every index pulse" condition used to stay set for ever, so a CoCo 3's disk kept NMIing
   the CPU once a revolution after a load.
6. **`ram` is a sync setting** and a per-model one, so a movie records the RAM size; the firmware is two ids (one
   for each model).

## 11. The relatives and the clones

Added 2026-12-23. The ROMs are local only, from MAME's sets, in `tests/data/local/firmware/dragon/`
([firmware.md](firmware.md) has the file names and SHA-1s).

| Model | What it is | What differs from its parent |
|---|---|---|
| `Dragon200` | Eurohard, Spain, about 1984: the Dragon 64 in a new case | The later 32K-mode BASIC (two bytes of it differ) |
| `Dragon200E` | The Dragon 200 for Spain | BASIC 1.4 in both ROMs, a character ROM outside the VDG, Spanish key legends |
| `TanoDragon` | Tano, America: the NTSC Dragon 64 | 14.31818 MHz, 262 lines, no PAL circuit; the later BASIC |
| `DragonPro` | The Dragon Professional, the prototype known as the Alpha | Section 11.2 |
| `CP400`, `CP400II` | Prologica, Brazil, 1984 and 1985 | A BASIC with Portuguese messages; the CP 450's Basic Disco; the Color II has four more keys |
| `MX1600` | Dynacom, Brazil | Its own copy of Color BASIC and Extended BASIC 1.1 |
| `LZColor64` | LZ and Novo Tempo, Brazil | Its own Color BASIC 1.1 and Extended BASIC 1.0 |
| `CD6809` | Codimex, Brazil | Its own BASIC and Disk BASIC |
| `MicroSep` | Mexico's schools (ILCE and SEP), 1987 | A 32K ROM: BASIC, and 4K at &F000 over the cartridge's window |

The clones are Color Computer 2 boards here: 64K, the same keyboard wiring, the RS-DOS controller, NTSC timing. The
Brazilian machines made PAL-M pictures (the NTSC line and frame rates, with PAL's colour). MAME runs them at the NTSC
clock and so does Vitrine, with NTSC's artefact colours; what a PAL-M television made of the high-resolution patterns
isn't modelled.

### 11.1 The 200-E's text

In the text modes a byte with bit 7 set is semigraphics, as ever. Any other byte is looked up in a 4K character ROM, at
`row << 8 | GM0 << 7 | code`, and the VDG takes the result as an external character with INV high (the board's link LK1
in its "normal" place). GM0 is PIA1 PB4. With it low, codes &00-&1F are lower case, &20-&3F accents and symbols,
&40-&5F capitals and &60-&7F figures and punctuation; with it high the set is the VDG's own, inverse half included. The
graphics modes are untouched. The keyboard's matrix is the Dragon's, so its controls keep the Dragon's names: `Key At`
types `;` and `Key SemiColon` types N with a tilde. The on-screen keyboard has the Spanish legends.

### 11.2 The Professional (Alpha)

XRoar's `dragonpro.c`, from Phill Harvey-Smith's tracing of a real one:
- a Dragon 64's board, with an 8K boot ROM at &8000 (seen twice) when PIA2 PA2 is high, as it is at power-on, and
  BASIC when it is low;
- PIA2 at &FF24: PA0 and PA1 are the sound chip's BDIR and BC1, port B its data; CA2 lets the disk controller's INTRQ
  through as the NMI, and its DRQ is CB1. Both of the PIA's interrupts are FIRQs;
- an AY-3-8912 at 1 MHz, heard through the sound multiplexer's fourth input. Its port drives the disks: bits 0-3 the
  drive, 4 the motors, 5 single density, 6 precompensation;
- a WD2797 at &FF2C-&FF2F with its registers in reverse order (&FF2F the command);
- a modem at &FF28, not fitted here: it reads &FF.

It takes no DOS cartridge, as the controller is its own. The boot ROM's menu wants `D` for a system disk (then Enter
once it is in the right-hand drive) or `B` for BASIC.

### 11.3 Loading

What the game shelf types (`src/host/typing/loading.cpp`): on the Professional `D` and Enter; on the others as on their
parents. Folders named after a machine ("Dragon Alpha", "Dragon 200-E", "CP 400", "MX-1600"...) pick it.
