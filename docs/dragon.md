<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Dragon core: the Dragon 32 and 64, and the Tandy Color Computer 2

Core id `dragon`, in `src/cores/dragon/`. Built overnight on 2026-12-11/12. Launcher maker: Dragon Data.

## 1. Status

**Working:**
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

**Measured:** 15 core tests (local media; they skip without), 7 device test files (in the repository); 37 of 42
surveyed TOSEC tapes reach their title (§9.1); see §9.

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
- MAME's dragon/coco drivers: not used for code (XRoar covers everything); its ROM set confirmed the firmware's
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

Sync: `model` (Dragon32, Dragon64, CoCo), `dos` (DragonDOS, SuperDOS, RSDOS, None; per model: DragonDOS on a Dragon,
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
