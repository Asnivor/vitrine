<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Commodore VIC-20 core

Built overnight on 2026-12-12 (branch `night2/vic20`). Core id `vic20`; the code is in `src/cores/vic20/` and the
VIC chip in `src/devices/video/vic6560/`.

## 1. Status

**Works:**
- The PAL VIC-20 (6561), the NTSC VIC-20 (6560) and Japan's VIC-1001 boot to BASIC and take typing from the GUI's
  default bindings (tested on both main models).
- The memory expansions as a sync setting: none (5K), 3K, 8K, 16K, 24K, 32K, 35K and the Super Expander (3K and
  its ROM): BASIC reports each one's bytes free.
- The VIC, cycle by cycle (from MAME's `mos6560` and VICE): the screen origin and size registers, 8x8 and 8x16
  characters, multicolour and reverse, the colour registers' timing to the pixel, the video matrix counter's wrap,
  the 6560's interlace and its raster register's lead, the light pen latch, the pots, the four voices through the
  DAC's measured curve, band-limited.
- The picture through a TV or Commodore's 1701/1702 (the VIC's composite signal decoded, PAL's delay line, the
  6561's measured colours, odd and even lines), or clean; the right pixel aspect.
- Media: the datasette (VIC-20 and C64 TAPs, PRG/P00/T64 as KERNAL saves, recording), a 1541 or 1541-II on the
  serial bus (D64, G64, written back), cartridges (PRG-style images with their load address, raw images with the
  address in their name, VICE's VIC20 CRT, a zip of a cartridge's parts merged into one), program files put in
  memory (BASIC moved and relinked to this machine's BASIC start) or loaded from a disk made for them.
- Loader acceleration (on by default): the KERNAL's wait for tape pulses is cut; the bytes loaded are the same.
- The debugger's services: memory domains (Main RAM, System Bus, Colour RAM, VIC; Debug with the test bench
  register), registers, disassembly, trace, exec, step and RAM-access hooks.
- Determinism: savestates replay exactly (the determinism test on PAL unexpanded and NTSC with 8K).
- The launcher (maker Commodore, the model pictures), libretro's "Commodore - VIC-20" box art, the on-screen
  keyboard in the VIC-20's colours, a TV bezel by default.

**Results** (§8): all 66 of VICE's VIC-20 test programs pass; tlr's split tests (the raster timing, the light pen on
PAL and NTSC) match real machines' dumps byte for byte; TOSEC samples load and run.

**Open:** §10.

## 2. The machines

| Model | Video | Clock | Frame | ROMs |
|---|---|---|---|---|
| VIC-20 (NTSC, 1981) | 6560 | 14.31818 MHz / 14 = 1.022727 MHz | 65 cycles x 261 lines (60.28 Hz); interlaced 525 lines over two fields | BASIC 901486-01, KERNAL 901486-06, characters 901460-03 |
| VIC-20 (PAL; the VC-20) | 6561 | 4.433619 MHz / 4 = 1.108405 MHz | 71 cycles x 312 lines (50.04 Hz) | BASIC 901486-01, KERNAL 901486-07, characters 901460-03 |
| VIC-1001 (Japan, 1980) | 6560 | as NTSC | as NTSC | BASIC 901486-01, KERNAL 901486-02, characters 901460-02 (katakana) |

### 2.3 Memory

5K of RAM on the board: 1K at $0000 and 4K at $1000 (the screen at $1E00, BASIC from $1001: 3583 bytes free). The
expansion port decodes RAM1-3 ($0400-$0FFF) and the 8K blocks BLK1 ($2000), BLK2 ($4000), BLK3 ($6000) and BLK5
($A000). With RAM in BLK1 the KERNAL moves the screen to $1000 and BASIC to $1201. The "memory" sync setting fills
them: 3K (RAM1-3: BASIC from $0401), 8K, 16K, 24K (BLK1-3), 32K (BLK1-3 and BLK5), 35K (all), and the Super
Expander VIC-1211A (3K and its 4K ROM at $A000, mirrored at $B000; firmware `vic20.superexpander`). A cartridge
takes the blocks it fills over from RAM.

## 3. The hardware

- **6502** (`devices/cpu/m6502`, NMOS), no cycle stealing: the VIC fetches in Phi1.
- **The VIC** (`devices/video/vic6560`, its README): see there. The machine runs it before the CPU's access each
  cycle (VICE's order).
- **Address decoding** (`machine.cpp`): the VIC's registers at $9000-$90FF (16, repeated), VIA1 wherever A4 is set
  in $9000-$93FF and VIA2 wherever A5 is (both at $9030, their outputs ANDed: VICE's `vic20.c`); the colour RAM's
  nibbles at $9400-$97FF (their upper bits the V-bus's); I/O 2 and 3 at $9800/$9C00 for the port.
- **The V-bus:** the VIC's bus is the board's RAM, the character ROM and the colour RAM; what it last carried (a VIC
  fetch, or the CPU's access to those) is what an empty address reads (VICE's `vic20_v_bus_last_data`).
- **VIA1 ($9110, its IRQ the NMI):** PA0 serial CLK in, PA1 DATA in, PA2-4 joystick up, down, left, PA5 fire (and
  the VIC's light pen), PA6 the datasette's sense, PA7 serial ATN out; CA1 RESTORE; CA2 the datasette's motor (on
  while low); port B the user port.
- **VIA2 ($9120, the IRQ):** port B the keyboard's columns (PB3 also the datasette's write, PB7 joystick right),
  port A its rows; CA1 the datasette's read; CA2 serial CLK out, CB2 DATA out (each through a 7406: high pulls the
  line low; an input floats high), CB1 SRQ in. The VIAs are `devices/io/via6522` (b2's 6522).
- **The keyboard matrix:** the KERNAL's decode table at $EC5E: column (PB) x 8 + row (PA); MAME's `vic20.cpp` draws
  it the same way, VICE's `vic20via2.c` comment transposed (it cost a first wrong guess).
- **The serial bus:** the C64's, run in lockstep with a 1541 (`devices/storage/drives/cbm1541`, at 1 MHz against
  the VIC-20's clock).

## 4. References and licences

- **MAME** `src/devices/sound/mos6560.cpp`/`.h` (Curt Coder, BSD-3-Clause, at f1a19821): the VIC's cycle model,
  ported (`licenses/MAME-mos6560-BSD-3-Clause.txt`); `src/mame/commodore/vic20.cpp` for the wiring and keyboard.
- **VICE** (GPL-2.0-or-later, the svn mirror at 24875d3b): `src/vic20/vic-cycle.c`, `vic-mem.c`, `vic.c` (the VIC's
  behaviour, which MAME follows), `vic20sound.c` (the DAC's measured curve, used), `vic-color.c` (the colours,
  used), `vic20mem.c`, `vic20via1.c`, `vic20via2.c`, `vic20iec.c` (the board's behaviour), `cart/vic20-generic.c`
  and `crt.c` (the cartridge files' rules).
- The VIC-20 ROM disassembly (zimmers.net `pub/cbm/src/vic20/vic20_rom_disassembly.txt`) for the KERNAL's tape and
  keyboard routines.
- VICE's test programs (`testprogs/VIC20`, through the libsidplayfp/VICE-testprogs mirror), local only.

## 5. Firmware

Declared by the core and found by SHA-1 anywhere in the firmware folders (none ship: they are Commodore's):

| Id | ROM | SHA-1 |
|---|---|---|
| `vic20.kernal.pal` | KERNAL 901486-07 | ce0137ed69f003a299f43538fa9eee27898e621e |
| `vic20.kernal.ntsc` | KERNAL 901486-06 | 06de7ec017a5e78bd6746d89c2ecebb646efeb19 |
| `vic20.kernal.vic1001` | KERNAL 901486-02 (or NEC P22081-206) | c9ead45e6674d1042ca6199160e8583c23aeac22 |
| `vic20.basic` | BASIC 901486-01 | 587d1e90950675ab6b12d91248a3f0d640d02e8d |
| `vic20.chargen` | characters 901460-03 | 4fd85ab6647ee2ac7ba40f729323f2472d35b9b4 |
| `vic20.chargen.vic1001` | characters 901460-02 (or NEC P22101-207) | dae61ac03065aa2904af5c123ce821855898c555 |
| `vic20.superexpander` | the Super Expander's 4K (zimmers.net `pub/cbm/vic20/roms/tools/4k/Super Expander.prg`, its load address dropped) | aa92ac00a945d8496d7f2bf1c869736ee840d7c5 |
| `vic20.1541ii`, `vic20.1541.c000`, `vic20.1541.e000` | the drives' DOS (the C64 core's files) | as the C64's |

Sources (local only, `tests/data/local/firmware/vic20`): zimmers.net `pub/cbm/firmware/computers/vic20/` (the
SHA-1s match MAME's sets). Its 901486-04 is 8191 bytes (a bad dump) and isn't declared.

## 6. Media

| Slot | Extensions | What |
|---|---|---|
| Tape | tap, prg, t64, p00 | The datasette. A TAP plays its pulses (a VIC-20 TAP, platform 1, at the VIC-20's clock; a C64 TAP scaled); a program file is put in memory, loaded from a disk, or saved to tape as the KERNAL saves it ("Program files"). Recording writes a VIC-20 TAP. |
| Drive 8 | d64, g64 | With a drive fitted. Autostart types LOAD"*",8 (or ,8,1 when the first file isn't BASIC) and RUN. |
| Cartridge | crt, prg, bin, rom, a0, b0, 20, 40, 60, 70 | A cartridge, in with the power off (the machine powers on with it). |

### 6.1 Loader acceleration

The "Accelerate loaders" sync setting (on). The KERNAL reads tape by interrupts (VIA2's CA1 at each pulse; T2
measures it, T1 times out); between them it waits in a loop at $F92F (the loop is found by its bytes, the same in
every KERNAL). When the CPU begins that loop, the core skips whole turns of it (the turn's length is measured, two turns of the same length in a row, and remembered; the turn that also counts the clock is another length):
it clocks the two VIAs through each (on copies first: a turn in which a timer would raise a flag isn't skipped) with
the tape's read line as it will be, and winds the tape on as far, stopping before the next falling edge. The CPU
then goes round the loop as if those turns had run, and meets the pulse with its timers where they would be: the
same bits, the same bytes (the test compares memory after an accelerated and a real-time load). The VIC isn't
clocked through the skipped time (the KERNAL blanks the screen while loading). The KERNAL's loading takes half the time (Abductor: 996 frames against 1954). Turbo loaders, which use their own
loops, aren't sped up.

### 6.2 Cartridges

After VICE's rules (`vic20-generic.c`): a file 2 bytes over a multiple of 2K has its load address first; a raw
image goes where its name says ("[A000]", "-6000", ".a0") or at $A000; a ROM smaller than its 8K block shows through
the rest of it. TOSEC's VIC-20 "CRT" files are these images, not VICE's CRT format, and its multi-part cartridges
are zips of parts: the core merges them (`merge_files`) into one VIC20 CRT.

**Banked cartridges** (2026-12-12, `banked.cpp`, after VICE's `src/vic20/cart`). A VIC20 CRT of another type, or a
raw image of a banked cartridge's size, is one of:

| Type (CRT number) | Raw image | What it maps |
|---|---|---|
| Mega-Cart (1) | 2M | ROM low and high halves, 128 banks of 8K each ($9D00, $9C80, counting after a $9E00 reset); 32K RAM; 8K battery RAM at $0400 and in I/O 2/3 ($9D80) |
| Behr Bonz (2) | 2M, named "behr"/"bonz" | 128 banks of 16K over BLK1-3 and 5, chosen once by a write to I/O 3 (which resets) |
| Vic Flash Plugin (3) | 4M | an Am29F032B (A0 and A1 swapped) banked into BLK5 ($9800, $9801); 32K RAM in BLK1-3, 5 and RAM1-3 |
| UltiMem (4) | 8M (512K named "ultimem") | an S29GL064N and 1M RAM banked into every area, registers at $9FF0 (off and on by $9F55/$9FAA/$9F01; its own power cycle) |
| Final Expansion 3 (5) | 512K | an Am29F040B and 512K RAM in its modes ($9C02, $9C03, locked in the start mode until BLK5 is written) |
| Rabbit (6), Super Expander (7), Mikro Assembler (8), Write Now (9) | — | ROM in I/O 2/3 or blocks, 3K RAM at $0400 |

The flash chips are Vitrine's own model (`devices/nvram/am29f040`, with the S29GL064N added). A cartridge whose flash
was written offers it back as a raw image (the GUI's written-media prompt); the Mega-Cart's battery RAM is the
core's SaveRam (`Vic20-MegaCart-nvram`), kept between sessions and given to whichever Mega-Cart goes in. Tests:
`vic20_cart_tests.cpp` (each type's registers on built images; VICE's `fetest` on an FE3 and the UltiMem's
`banktest` on a booted machine). The UltiMem's own menu comes up from its author's sample images, 512K and 8M. Not tried: real Mega-Cart, FE3 and VFP menus (no image to hand; the FE3's
firmware is source only, ops/FE3-Firmware, built with dasm).

## 7. Controls and settings

- **Keyboard:** the C64 core's names (BizHawk has no VIC-20 core; the C64's keyboard is the VIC-20's, key for key),
  so the default bindings are the C64's: by position on a UK keyboard, F1-F7 left to the on-screen keyboard.
- **Control port:** one joystick ("P1 Up" ... "P1 Button"), or paddles ("P1 Paddle X/Y", their buttons the
  joystick's left and right lines), or a light pen ("Pen X/Y" follow the pointer, "Pen On Screen" holds it to the
  glass): the "port" sync setting.
- Power, Reset (the VIC-20 had no reset button: the RESET line), the datasette's keys, the disk queue's buttons.
- **Sync settings:** model, memory, drive, program files, port, autostart, accelerate loaders, the test bench
  register.
- **Settings:** the TV or monitor, the signal (composite or clean), the 1701/1702's holds.

## 8. Tests and results

- `src/devices/video/vic6560/tests/vic6560_tests.cpp` (`[vic6560]`): the chip (its README).
- `src/cores/vic20/tests/vic20_boot_tests.cpp` (`[vic20]`, local ROMs): each model's banner, each memory
  expansion's bytes free, typing through the default bindings (PAL and NTSC), the frame rates, determinism, the
  debugger's services.
- `src/cores/vic20/tests/vic20_media_tests.cpp` (`[vic20]`, local media): the cartridge files' rules; a cartridge
  that starts itself (Gorf); a BASIC program put in memory, relocated for 8K and RUN (Blitz); a TAP through the
  KERNAL, the same memory with acceleration as without it and sooner (Abductor); a D64 through a 1541-II (Alien
  Hunter).
- `src/cores/vic20/tests/vic20_testprogs_tests.cpp` (`[.testprogs-vic20]`, hidden): VICE's test bench list for xvic
  (its "exitcode" tests), results in `build/vic20-testprogs.txt`.

### 8.1 VICE's test programs

**66 of 66** (2026-12-12), on a PAL VIC-20 with the memory each asks for: `VIC20/via_mapping` 2, `via_t1crash` 2,
`via_t1irqack` 4, `via_wrap` 4, `viavarious` 15, `via_sr` 32, `via_pb7` 2, `interrupts/irqnmi` 4,
`memory-expansions` 1.

What it took:
- the interrupt lines a cycle late (`irqnmi`: 0 of 4 before);
- the 6522's shift register, after VICE's `viacore.c`, and T2's 8-bit mode with it (`via_sr`, `via_wrap`,
  `viavarious` 20-21), and T1's PB7 set high as ACR bit 7 is set (`via_pb7`, `viavarious` 10-13, which VICE's own
  readme lists as failing on VICE). Both are opt-in in the shared `devices/io/via6522` (the BBC Micro, the 1541 and
  the Oric keep b2's model), turned on for the VIC-20's two VIAs.

### 8.2 tlr's split tests (the VIC against real machines)

Daniel Kahlin's `testprogs/VIC20/split-tests` measure the VIC cycle by cycle and leave their results at
$17C0-$1BFF; dumps of that memory from real machines come with them (`[.testprogs-vic20-split]`):

| Test | Machine dumped | Result |
|---|---|---|
| `timing/timing.prg` (the raster register against the CPU) | PAL, 6561E | **identical** (1088 bytes) |
| `lightpen/lightpen.prg` (the light pen's latch, triggered by VIA1's PA5) | PAL, 6561E | **identical** |
| `lightpen/lightpen_ntsc.prg` | NTSC, 6560-101 | **identical** |
| `timing/timing_ntsc.prg` | NTSC | not compared: the dump is of another revision of the program (R01C) |

The light pen needed two things: VIA1's PA5, driven low as an output, pulls the line (it is the joystick's fire and
the VIC's LP pin together), and the line is latched a cycle after the CPU's write.

Tokra's `vic_9000test` (a mid-screen write of the X origin, the video matrix counter's odd carries) compared by eye
with his photographs of a real PAL VIC-20 at values 25, 28, 36 and 68: the split and the rows after it agree at 25,
28 and 68 (where VICE goes wrong at 68, as its readme says); at 36, where the real chip jumps about 140 characters
forward, ours jumps there too but draws a whole character row before it where the photograph shows a line or two.
An open item (§10). (2026-12-12: a LOAD typed by hand as soon as BASIC is ready, with a 1541 powered on with the
machine, loads; the hang once noted here no longer happens.)

### 8.3 TOSEC samples

Runs of random samples through `vitrine-cli` (`tools/vic20/batch.py` in the scratch tools, not committed), each
screen looked at:
- 36 cartridges: 30 start (title or game), 2 are 16K adventure ROMs at $4000 started by SYS 32592 (as their names
  say), 4 are TOSEC's overdumps (`[o]`) or bad dumps, refused as not VIC-20 cartridge images.
- 18 TAP games (3000 frames each, accelerated): all load through the KERNAL; 11 reached their title or game
  within the minute, the rest were still loading (long tapes) or loading their next part.
- 36 PRG games: all load; the multi-part ones then ask for their next part from the tape (press PLAY), and those
  needing more memory than chosen fail as on a real VIC-20 (the memory is a sync setting: choose it as the game's
  label says).

Test media (local only, `tests/data/local/vic20/`): TOSEC's VIC-20 set (2012-04-23, archive.org
`Commodore_VIC20_TOSEC_2012_04_23`), unpacked by kind in `tosec/`, the test files in `media/`.

## 10. Open items

- The shift register under an external CB1 clock (modes 3 and 7: nothing on the VIC-20 drives one) and CB1 as its
  clock output aren't modelled.
- Tokra's $9000 test at value 36 (§8.2): rechecked 2026-12-12. The jump forward to the "HIJK..." row matches the
  photograph, and 52 matches throughout; but where the photograph shows a line or two of the row before it, the
  core draws a whole character row of it. Not changed: what the chip does there isn't known beyond the picture.
- The banked cartridges' own menus but the UltiMem's are untried (no images; §6.2); the UltiMem's 16M board; Minimon (a switchable
  monitor in I/O 2/3, VICE's `minimon.c`); the IEEE-488 and other I/O cartridges.
- The user port's devices, RS-232.
- The VIC's own blanking and sync timings aren't documented: the core draws a 4.7 us line sync and broad pulses on
  three lines near the top of the frame.
