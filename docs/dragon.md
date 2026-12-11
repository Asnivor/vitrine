<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Dragon 32 and 64 core

Core id `dragon`, in `src/cores/dragon/`. Built overnight on 2026-12-11.

## 1. Status

**Working:**
- **Both models boot** to BASIC: the Dragon 32 (32K) and the Dragon 64 (64K, its 32K-mode BASIC at power-on and
  its 64K-mode BASIC on `EXEC`), PAL, with or without a disk cartridge (DragonDOS 1.0 or SuperDOS E6).
- **The 6809E** (`devices/cpu/m6809`), cycle by cycle, ported from XRoar: passes Martin Åkesson's MC6809
  integration suite and the data sheet's cycle counts; the undocumented opcodes as measured.
- **The SAM** (`devices/logic/mc6883`): decode, both map types, the three rates (POKE 65495 and 65497) with their
  interleave, the video counter and its glitches.
- **The VDG** (`devices/video/mc6847`): every text, semigraphics and graphics mode, mid-line mode changes, CSS;
  the PAL circuit's 50 inserted lines (312 a frame, 49.97 Hz), the Dragon 64's inhibited HS during them.
- **The PIAs** (`devices/io/mc6821/pia6821`, the full chip), the keyboard matrix with ghosting, the two joysticks
  through the DAC comparator, the 6-bit DAC, the single-bit sound and the sound multiplexer at XRoar's measured
  levels, the Dragon 64's ACIA (registers only).
- Determinism (save at N/2, run to N, reload, replay) and state round trips.

Still to come in this session: see §9.

## 2. The machines

| | Dragon 32 | Dragon 64 |
|---|---|---|
| Made | 1982, Dragon Data, Port Talbot | 1983 |
| CPU | Motorola MC6809E, 0.89 MHz (1.78 MHz in the SAM's fast modes) | same |
| RAM | 32K (4532s: half-good 64K chips) | 64K (4164s); TY = 1 gives all 64K |
| ROM | 16K: Microsoft Extended Color BASIC, Dragon Data's version | two 16K BASICs: the 32K mode's (as the Dragon 32's, plus the ACIA) and the 64K mode's (PIA1 PB2 low selects it) |
| Video | MC6847 VDG, PAL (a 14.218 MHz crystal; a circuit inserts 25 lines twice a frame) | same; HS inhibited during the inserted lines |
| Sound | 6-bit DAC (PIA1 PA2-7) and a single-bit output (PIA1 PB1), through a 4-way multiplexer (DAC, tape, cartridge) | same |
| I/O | 2 x MC6821 PIA, cassette (motor relay on PIA1 CA2), 2 analogue joysticks, Centronics printer, cartridge port | + MOS 6551 ACIA (RS-232) |

The **Tandy Color Computer 1 and 2** are the same design (SAM, VDG, two PIAs, NTSC at 14.31818 MHz, a different
keyboard matrix, Color BASIC + Extended BASIC, RS-232 by bit-banging). Decision (open questions): **not models of
this core yet**; the shared chips are ready for them (§9).

## 3. References and their licences

- **XRoar** by Ciaran Anscomb, www.6809.org.uk/xroar, **GPL-3.0-or-later**. The most accurate Dragon emulator, and
  the source of the 6809, SAM, VDG and PIA ports and of the machine's wiring, PAL circuit, sound levels and
  palette. Cloned from www.6809.org.uk/git/xroar.git (commit 0b5fe36a, 2026-12-07) into
  `G:\Repos\vitrine-wt\tools\dragon\xroar` (reference only, not vendored as a whole). Every ported file carries
  XRoar's notice and a `Derived from:` line; THIRD-PARTY-NOTICES lists them.
- **mc6809-core** by Martin Åkesson (Apache-2.0): its integration test suite (the asm and binary are vendored as
  test data).
- MAME's dragon/coco drivers were not needed: XRoar covers everything, and is the reference the Dragon community
  measures against.

## 4. Firmware (local only, never committed)

From TOSEC's "Dragon Data Dragon (2012-04-23)" set on archive.org (`Dragon_Data_Dragon_TOSEC_2012_04_23`), copied
to `tests/data/local/firmware/dragon/` under MAME's names:

| id | file | SHA-1 | source (TOSEC) |
|---|---|---|---|
| `dragon.d32` | d32.rom | f2dab125673e653995a83bf6b793e3390ec7f65a | Dragon 32 BIOS (1982) |
| `dragon.d64_1` | d64_1.rom | f119506eaa3b4b70b9aa0dd83761e8cbe043d042 | Dragon 64 BIOS (1983) [24Kb RAM] (the 32K mode) |
| `dragon.d64_2` | d64_2.rom | e3c8986bb1d44269c4587b04f1ca27a70b0aaa2e | Dragon 64 BIOS (1983) [48Kb RAM] (the 64K mode) |
| `dragon.dragondos` | ddos10.rom | a8918c71d319237c1e3155bb38620acb114a80bc | Dragon DOS ROM (1982) |
| `dragon.superdos` | sdose6.rom | ef157016386ed463374de6bac84d1f8ce654ed80 | Operating Systems: Super DOS E6 v6.0 (its .dgn's 16-byte header removed) |

The D32 and D64 SHA-1s are MAME's (dragon32, dragon64 sets).

## 5. Design

- **One clock:** ticks of the PAL Dragon's 14.218 MHz crystal (XRoar's timebase, at the Dragon's frequency). The
  SAM gives each CPU cycle's length in ticks (16 slow, 8 fast); the VDG's timing is in ticks (912 a line). A
  frame is 312 lines (262 of the VDG and the PAL circuit's 50) = 284544 ticks: **14218000 / 284544 = 49.97 Hz**.
- **The CPU drives time.** Each bus cycle the CPU makes goes through `Machine::cpu_cycle`: the SAM decodes it,
  time advances by its ticks (running any events due: the VDG's HS edges, the PAL circuit's, the PIAs' delayed
  IRQs and strobes), the IRQ and FIRQ lines are sampled from the PIAs, then the access happens (as XRoar orders it:
  the clock advances before the data moves).
- **The VDG renders lazily**: up to "now" when something changes the display (a mode bit, the SAM's base), and at
  each line's end; its bytes come from RAM through the SAM's video counter.
- **No virtual calls per cycle**: the CPU and VDG are templates over their links; the PIAs, SAM and the rest are
  concrete members.
- A frame ends at the VDG's field sync (FS rising), at an instruction boundary.

## 6. Controls

Every key by its legend (`Key A`... `Key ENTER`, `Key CLEAR`, `Key BREAK`, `Key Up`/`Down`/`Left`/`Right`,
`Key SHIFT`, `Key At`, `Key Colon`, `Key SemiColon`...), the two joysticks (`P1` the right-hand port, `P2` the left,
Up/Down/Left/Right/Fire: each direction drives the pot to its end), `Reset` (the reset button: a warm start),
`Power`, and the cassette keys. Lag = the keyboard was not scanned this frame.

## 7. Settings

Sync: `model` (Dragon32, Dragon64), `dos` (DragonDOS, SuperDOS, None; DragonDOS by default, as XRoar fits one),
`auto_tape`. Cosmetic: `volume`, `palette` (the Dragon 64's measured colours, or the data sheet's).

## 8. Media

- **Tape** (`.cas`, `.wav`, `.csw`): the deck follows the motor relay.
- **Cartridge** (`.rom`, `.ccc`, `.dgn`, `.bin`): 8K or 16K at &C000, autostarting (CART tied to Q, toggled once a
  line); it takes the disk cartridge's place, and the machine powers on with it.
- **Disks** (with a DOS cartridge): two drives, `.vdk`, `.dsk`/`.jvc` (and the flux formats), through the WD2797
  (`devices/storage/floppy/controllers/wd1772` in its 2797 mode): DRQ on CART (FIRQ), INTRQ on NMI when the
  latch enables it.

## 9. Open items

(Filled in as the work goes on.)
