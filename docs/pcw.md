<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Amstrad PCW core

Core id `pcw`, launcher maker "Amstrad". Code in `src/cores/pcw/`; the keyboard and printer controllers run on the
new shared MCS-48 CPU (`src/devices/cpu/mcs48/`).

## Status (2026-12-13)

**Works**
- The PCW8256, PCW8512, PCW9256, PCW9512 and PCW9512+ boot CP/M Plus from a disk: the power-on boot program is run
  from the printer controller's ROM (40026 or the 9512's 40103), loads the boot sector and runs it.
- CP/M answers a command typed through the keyboard's controls. The keyboard is the real thing: the 8048 runs
  its ROM (40027), scans the matrix and sends the keys over its serial link into &3FF0-&3FFF of block 3.
- The 8256/8512's printer controller is the real thing too: the 8041 runs its ROM (40026). CP/M asks it for the
  printer's state as it starts. The steppers and pins are modelled as MAME has them; no printout is kept.
- Games boot from GameBase disks: Bounder (CP/M with PROFILE.SUB), Inhumanos and Knight Lore (own loaders),
  among others.
- Video: the roller RAM, the scroll register, inverse video, the screen switched off. The picture goes through
  the CRT monitor (green or paper-white phosphor) or is shown clean.
- The beeper, the 300 Hz interrupt counter, the uPD765 with its interrupt on INT or NMI, and TC.
- Savestates, determinism, the debug services, the on-screen keyboard and the bindings.

**Doesn't work yet**
- **The 180K 9512 discs in the SymbOS set are single-sided dumps of double-sided discs.** Their boot sector is
  the 720K master's: its loader reads track 0 side 1, which the dumps lack, and after two index holes the FDC
  reports Missing Address Mark and the loader recalibrates and retries. They need a real single-sided 9512 system
  disc to be tried. The 720K 9512 CP/M master in the set boots fully (see Tests).
- **Some GameBase discs aren't boot discs.** The boot program sums the whole boot sector and wants &FF (the 8256's
  program) or 1 (the 9512's). Of the local set, 243 discs are 8256 boot discs and 7 are 9512 ones (Knight Lore
  9512, Abadia del Crimen 9512, Poli Diaz 9512, Sirwood B, the SymbOS set's two). The rest sum to something else:
  - 13, among them Blagger, Guardian, Southern Belle and Level 9's Lancelot and Scapeghost, have a blank first
    sector. They are run from CP/M, booted from another disc.
  - Gnome Ranger, Dungeon Master and a few others are not boot discs either.
  - 29 aren't DSK images at all (`.pcw` snapshots, CPC discs).
- **No LocoScript disc** is in the local set: LocoScript is untested.
- The 9512's parallel port is a stub: &FC reads as a byte the printer has taken (0) and &FD as a printer that is
  there and idle, with no printout. Its status is what the 9512's CP/M printer driver waits on (see Decisions).

## The machines

| Model | RAM | Drive A | Drive B | Monitor | &FC/&FD | Boot program from |
|---|---|---|---|---|---|---|
| PCW8256 | 256K | 3" SS 40-track (180K) | - | green | 8041 printer controller | 40026 |
| PCW8512 | 512K | 3" SS 40-track | 3" DS 80-track (720K) | green | 8041 printer controller | 40026 |
| PCW9512 | 512K | 3" DS 80-track | - | paper-white | parallel port (stub) | 40103 |
| PCW9256 | 256K | 3.5" DS 80-track | - | paper-white | parallel port (stub) | 40026 |
| PCW9512+ | 512K | 3.5" DS 80-track | - | paper-white | parallel port (stub) | 40103 |

The PCW10 is a 9512+ in another case. The PcW16 is a different machine, with a core of its own ([pcw16.md](pcw16.md)).

## The hardware as emulated

**Clocks.** The 32 MHz crystal / 8 gives the Z80 4 MHz. The screen's pixels run at 16 MHz, 1024 to a 64 us line,
312 lines to a frame. A frame is 79,872 cycles, giving 50.08 Hz. The gate array's screen fetches hold the Z80 for
47 cycles in each displayed line. This is MAME's figure, and makes the machine about 15% slower than 4 MHz.

**Memory.** Ports &F0-&F3 page &0000, &4000, &8000 and &C000.
- Bit 7 set: the block number is in bits 6-0, for reads and writes (the extended mode).
- Bit 7 clear: the write block is in bits 2-0 and the read block in bits 6-4 (the CPC-like mode). &F4's bits 7-4
  force a bank's reads to its write block (b7 &C000, b6 &0000, b5 &8000, b4 &4000).
- Blocks wrap at the RAM's size.
- Reads of the top 16 bytes of block 3 give the keyboard, wherever block 3 is paged.

**Boot.** The machine has no ROM. At power-on the printer controller feeds the Z80 its boot program over the bus:
it sends LDI instructions and supplies their data from its own ROM's page 3. As MAME does, the core puts the
program (&300-&3FF of the printer controller's ROM) in the cleared RAM at &0002. It patches the controller's
first jump to skip the feed. The program:
1. sets the banks;
2. loads track 0 sector 1 to &F000;
3. checks its checksum: the 512 bytes must sum to &FF (8256), or 1 (9512: its copy of the program has DEC A for
   INC A);
4. jumps to &F010.

**Screen.** 720 x 256 pixels, 90 columns of 8-pixel cells. Each line's address comes from the roller RAM: a
512-byte table at &F5's block (b7-5) and offset (b4-0 x 512). Each 16-bit entry gives the block (bits 15-13),
the address in 16-byte units (12-3) and the row in the cell (2-0); a line's 90 bytes lie 8 apart. &F6 is the
first line's entry. &F7: b7 inverse, b6 the screen on. Switched off, the screen shows the ink's colour, as
MAME reads it (dark when inverted, as the boot program leaves it while it loads). Only the first 128K can be
shown.

**Interrupts.**
- The 300 Hz tick counts in a 4-bit counter, read in &F4 and &F8's bits 3-0. INT is held while the counter isn't
  zero, and reading &F4 clears it. CP/M's interrupt routine reads &F4 six times a frame.
- System control (&F8) commands 2/3/4 put the FDC's interrupt on NMI, INT or neither. Its rising edge on NMI holds
  NMI until it is moved. The 8256/8512/9256's CP/M runs the FDC on NMI; the 9512's CP/M puts it on INT and its
  interrupt routine handles the result (see Decisions).
- In non-DMA mode the FDC's interrupt line is also up while a byte waits in the execution phase. CP/M's NMI routine
  is entered on the first byte of a sector and polls for the rest.

**System control** (&F8 writes, MAME's list):
- 0 the bootstrap ends;
- 1 reboot (the boot program runs again);
- 5/6 TC on/off;
- 7/8 the screen (nothing);
- 9/10 the motors;
- 11/12 the beeper.

&F8 reads: b6 the frame flyback, b5 the FDC's interrupt, b4 set (MAME's 50 Hz option), b3-0 the counter.

**FDC.** A uPD765A on ports &00/&01, mirrored to &7F, in non-DMA mode. Only US0 is wired, so units 2 and 3 are A and
B again. TC (command 5) ends a read or write normally; without it a read ends with EN, and the boot program
rejects that. The shared controller gained `terminal_count()` for this. A busy FDC is caught up every 16 cycles,
so its interrupt comes on time. Sense Interrupt Status acknowledges an interrupt and never raises one of its own:
the shared controller gained that distinction too (`enter_result_prepared(false)`), as the 9512's CP/M, with the FDC
on INT, checks for an interrupt with the very command that would otherwise cause one (see Decisions).

**Keyboard.** The 8048 (5 MHz: a machine cycle is 12 Z80 cycles) scans 12 lines and sends 16 bytes over a
two-wire serial link. Each message is 4 bits of the byte's place and 8 bits of data, a bit taken as the clock
falls; four changes of the data line with the clock still begin a message again (MAME's receiver). Its firmware:
- swaps the low seven bits of lines 9 and 10, so &3FF9 holds DEL<- alone and &3FFA the rest of line 9 with ALT;
- builds &3FFC-&3FFF itself: &3FFF's bit 6 toggles each scan, its bit 7 is set;
- combines keys through its table at &300.

T0 reads low and T1 high, and /INT isn't asserted, as MAME wires them.

**Printer controller (8256/8512).** An 8041 at 11 MHz on &FC (data) and &FD (status, command). It drives the
9-pin head (P1 and P2 bit 0) and the head and paper steppers through a shift register (P2 bits 1-3). The steppers
move when a 555 monostable fires (242 us after the strobe), the pins likewise (165 us). It reads the bail bar
(P2 b7, in), the head's left-margin sensor (T0) and the paper (T1). This is MAME's model.

**Parallel port (9512 and later).** &FC is the data byte out (it reads back as 0, as if the printer had taken it) and
&FD its handshake and status: bit 1 busy (0 ready), bit 0 acknowledge (1 done), bits 7 and 5 high when the printer is
selected and has no error. &BD is a printer that is there and idle. Writing it is not modelled beyond that: no
printout is kept. MAME's &DF leaves bit 5 low, and the 9512's CP/M (its startup's DAISY command) waits for it, so
MAME's answer would spin for ever.

**Beeper.** A fixed tone (MAME's 3750 Hz) the gate array gates, through the band-limited synth.

**Monitor.** The CRT monitor device with a Commodore 1084S-style profile (a computer monitor, 3% overscan). It is
fed the gate array's syncs: the line sync 75 pixels wide, the frame sync 4 lines from line 280. The picture is
from pixel 184 after the line sync, and from 16 lines before the first displayed line. Green (#4AFF20) on the 8256
and 8512, paper-white (#F4F4F0) on the others. The clean picture is 752 x 288 with a 16-pixel border, its pixels
59/64 of a square one wide and a scan line two high.

## References and licences

- **MAME** `src/mame/amstrad/pcw.cpp`, `pcw_v.cpp`, `pcw.h` (license GPL-2.0+, copyright-holder Kevin Thacker).
  Ported: the I/O map, the paging, the roller RAM's entries, the system control commands, the boot program's
  place in the printer ROM and the patch, the keyboard and printer controllers' wiring, the keyboard link's
  receiver, the printer's steppers and monostables, the joystick ports. Used under GPL-3.0-or-later; it has a
  row in `THIRD-PARTY-NOTICES.md`. GPL-2.0-or-later code needs no extra licence file: the combined work's text
  is `LICENSE`.
- **Intel**, *MCS-48 Family User's Manual* and *UPI-41A/42 User's Manual*: the MCS-48 CPU, Vitrine's own.
- **John Elliott's PCW8256/8512/9256/9512 keytop drawings** (seasip.info): the cursor-pad legends and the small
  digits on it.
- **CP/M Plus's own key table** (read from RAM once booted): the keys' legends, shifted and with EXTRA.
- **Distractions'** key table (a GameBase game): confirmed the line 9/10 swap.

## Firmware

| Id | File (MAME's pcw8256 set) | SHA-1 | Needed by |
|---|---|---|---|
| `pcw.keyboard` | `40027.ic801` (1K, the keyboard's 8048) | `210e7e25228c79d2920679f217d68e4f14055825` | every model (required) |
| `pcw.printer` | `40026.ic701` (1K, the printer's 8041; holds the boot program) | `91679cc5e07464ac55ef9a10f7095b2438223332` | 8256, 8512, 9256 |
| `pcw.printer9512` | `40103.ic109` (8K; holds the 9512's boot program) | `ebbf0ef19d39912c1c127c748514dd299915f88b` | 9512, 9512+ |

The files are local in `tests/data/local/firmware/pcw/` (prefixed `pcw8256_`) and are never committed. The
PcW16's `pcw16_pcw045.sys` there is not used.

## Controls

The keyboard (category "Keyboard"):
- the alphanumerics are "Key A".."Key Z" and "Key 0".."Key 9";
- "Key Space", "Key Return", "Key Enter", "Key Tab";
- "Key Shift", "Key Shift Lock", "Key Alt", "Key Extra", "Key Stop";
- "Key Exit", "Key Ptr", "Key Cut", "Key Copy", "Key Paste", "Key Can";
- "Key Del Left" (<-DEL), "Key Del Right" (DEL->);
- "Key Plus Box" ([+]), "Key Minus Box" ([-]);
- "Key f1/f2", "Key f3/f4", "Key f5/f6", "Key f7/f8";
- the punctuation: "Key Minus", "Key Equals", "Key Half" (1/2 @), "Key Left Bracket", "Key Right Bracket",
  "Key Semicolon", "Key Hash" (# >), "Key Section" (section sign, <), "Key Comma", "Key Period", "Key Slash";
- the cursor pad: "Key Pad 0".."Key Pad 9" and "Key Pad Period".

The cursor pad's control names stay "Key Pad 0" to "Key Pad 9" and "Key Pad Period", for compatibility with
movies. On the PCW8256/8512/9256/9512 drawings, the keys read EXCH/FIND (7), DOC/PAGE (8), UNIT/PARA (9), LINE/EOL
(4), up (5), WORD/CHAR (6), left (1), GRID (2), right (3), RELAY (0), down, and ENTER. The top row of the pad is
CAN, CUT, COPY and PASTE.

The machine also has "Reset" and "Power". With a joystick interface fitted there are "P1 Up/Down/Left/Right/Fire".

`default_bindings()` maps the PC keyboard:
- Esc is STOP, Backspace <-DEL and Delete DEL->;
- Ctrl is EXTRA and Left Alt is ALT;
- Page Up is [+] and Page Down [-];
- Insert is CAN, End EXIT and Print Screen PTR;
- keypad / * - are CUT, COPY and PASTE, and the keypad's digits are the cursor pad;
- the F-keys are left to the host's hotkeys.

The on-screen keyboard's style is `.osk.pcw`.

## Settings

Sync settings:
- `model`;
- `ram` (Automatic, 256K, 512K);
- `drive_b` (Automatic, None, Fitted);
- `joystick` (None, Kempston on &9F, Spectravideo or Cascade on &E0, dk'tronics on &A9 to &AB with its sound chip).

Settings (cosmetic):
- `display` (Monitor, Clean);
- `brightness`;
- `beep_volume`;
- `sound_volume` (the dk'tronics board's chip).

## The dk'tronics sound board and the joysticks (2026-12-29)

The ports and the joysticks' bits are from John Elliott's PCW hardware document (`hardware.pdf`, with JOYCE):
- The board has an AY-3-8912: &AA selects a register, &AB writes it and &A9 reads it. The joystick is on the chip's port,
  register 14: bit 6 fire, 5 up, 4 down, 3 right, 2 left, low when pressed.
- Cascade's is at &E0, as Spectravideo's is, with other bits: 7 fire, 4 up, 2 down, 1 right, 0 left, low when pressed.

No document gives the chip's clock. It is 1 MHz here, because the note tables of *Spirits*, *Bounder*, *Head over Heels*,
*Hero Quest*, *Pac-Mania* and *Knight Lore* are in tune at that (3822 or a part of it for a C). *Spirits* and *Hero Quest*
play as they start, *Pac-Mania* and *Knight Lore* once a key has been pressed.

## Media

Drives A and B (B only where fitted) take DSK and EDSK, and every other format `load_disk_image` reads. A disk
written to comes back as its own format, or as an EDSK. Drive sounds are "3inch", or "3.5inch" on the 9256 and
9512+. The 8256's drive A is single-sided: side 1 reads side 0.

## Tests

`src/cores/pcw/tests/pcw_tests.cpp`, tag `[pcw]`; the tests that need local files say "(local)" and skip
without them.
- The firmware is declared with its SHA-1s. Without the controllers' ROMs, creating the machine fails with a
  message.
- The 8256, 8512 and 9256 boot CP/M Plus. The test uses Draughts' disc with its PROFILE.SUB deleted, and reads
  the screen through CP/M's own font, found in RAM.
- CP/M answers `dir` typed through the controls on those three models: "A>dir", then the listing.
- The 9512 and 9512+ boot the 9512 CP/M master's loader, and its progress bar is drawn.
- The 9512 and 9512+ boot CP/M Plus from the 720K 9512 master (PROFILE.SUB deleted) and answer `dir`: the
  banner, "A>dir", then the listing ("RAMTEST").
- The keyboard controller's bytes: a key's bit; DEL<- in &3FF9; f5 and ALT in &3FFA (the swap).
- Determinism: a run with a disk, saved halfway and replayed, gives the same digest.
- Bounder, Inhumanos and Knight Lore boot.
- `[mcs48]`: the CPU's own tests.

Results (2026-12-13, win-msvc-debug): `[pcw]` 9 test cases, 87 assertions, all pass. `[mcs48]` passes: 6 cases,
32 assertions. `[allcores]`, `[osk]`, `[debugger]`, `[firmware]` and `[upd765]` (38 cases, 316,316 assertions) pass.
The full ctest run passes: 1159 of 1159 (3387 s, -j 3).

## Open items

1. A real single-sided 9512 system disc: the 180K 9512 discs locally are single-sided dumps of double-sided
   discs, whose loader reads side 1.
2. A test that boots CP/M, changes disc and runs a game from a non-boot disc (Blagger, Guardian).
3. LocoScript: no disc locally.
4. The 9512's Centronics port and its daisywheel printer's interface; a printout from the 8256's printer (the
   pins are fired already).
5. *Bounder*, *Loopz* and *Fruity Frank* have code that writes the dk'tronics board's ports, or bytes that look like it,
   but played nothing there in a minute (2026-12-29).
6. The video wait states: MAME's 47 cycles a line, as a block at the line's start. The gate array's real pattern
   is unknown.
7. The frame layout (the flyback's lines, where the 300 Hz ticks fall in the frame) is a reasoned guess.
8. "2 disc drives" is reported on an 8256 too. This is probably what CP/M says, since it can't tell; unchecked.

## Decisions

- **The keyboard and printer controllers run their real ROMs** on a new shared MCS-48 core. This avoids guessing
  their protocols: the keyboard's bytes &3FFA-&3FFF, and the printer controller that CP/M talks to as it starts.
  The keyboard matrix's line 9/10 swap fell out of this.
- **The boot program is put in RAM, with MAME's patch to the printer controller** (skipping its bus feed), rather
  than feeding the Z80 over the bus.
- **INT is held while the 300 Hz counter isn't zero**, cleared by reading &F4. MAME uses a 100 us pulse instead.
  CP/M reads &F4 in its interrupt routine.
- **The uPD765 got a TC input** (`terminal_count()`; its state section is now version 3, and older states read).
  The PCW's boot program and BIOS end every transfer with TC and reject the EN result.
- **The FDC's data request is part of its interrupt line** (in the core, from the MSR's RQM and EXM). The shared
  controller wasn't changed for this.
- **The screen switched off shows the ink's colour** (MAME's reading of the hardware).
- **Sense Interrupt Status doesn't raise the FDC's interrupt** (2026-12-13). The shared uPD765 had raised it with
  every command's result phase, SIS included. The 9512's CP/M puts the FDC's interrupt on INT (the 8256's leaves it
  on NMI) and checks for it by polling SIS; each SIS then interrupted it, and its interrupt routine read the SIS
  result out from under the routine that had sent it, which sent another SIS, for ever: the screen stayed off and
  CP/M hung. `enter_result_prepared(bool raise)` now lets SIS alone leave the line low. The shared controller's
  README and a test record it.
- **The 9512's parallel port answers &BD** (2026-12-13): a printer there and idle, with bit 1 (busy) clear, bit 0
  (acknowledge) set and bits 7 and 5 (no error, selected) set. MAME's &DF has bit 5 low; the 9512 CP/M's DAISY
  setup spins on it. The data byte (&FC) reads as 0, as if taken.
