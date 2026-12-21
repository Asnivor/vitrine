# The TRS-80 Model I and Model III core

**Status (2026-12-13):** working for both machines. All three models boot to BASIC (local firmware) and answer
`PRINT 6*7`; the Model I boots TRSDOS 2.1 from a JV3 image and lists a directory; the Model III boots TRSDOS 1.3
from a DMK; a BASIC tape loads with `CLOAD`, accelerated and in real time to the same memory, and recorded tapes
load by name with `CLOAD"T"`; `/CMD` programs
quickload; the FD1771 (Model I) and FD1793 (Model III) controllers run the disks. A game from a disk image and the
ROM's `SYSTEM` loader are not yet verified (open items below), and the picture is drawn directly rather than
through the shared CRT monitor.

## The machines

| `model` | Machine | RAM | ROM | Interrupts | Disks | Cassette |
|---|---|---|---|---|---|---|
| `LevelI` | Model I, Level I BASIC | 4K | 4K (`trs80_level1.rom`) | none | none | 250 baud |
| `LevelII` (default) | Model I, Level II BASIC | 16K; 48K with the Expansion Interface | 12K (three 4K ROMs) | 40 Hz from the EI (25 ms) | FD1771 with the EI | 500 baud |
| `ModelIII` | Model III | 48K | 8K + 4K + 2K | 30 Hz; cassette edges on E0/E4; FDC on NMI | FD1793, one or two 5.25" drives | 500 or 1500 baud |

The Z80 runs at 1.774083 MHz (Model I, the 10.6445 MHz master / 6) or 2.02752 MHz (Model III, 20.2752 MHz / 10).
The frames are 29,568 and 33,792 CPU cycles; the picture is 60 Hz (Model I 10.6445 MHz / 672 dots / 264 lines;
Model III 12.672 MHz / 800 / 264).

## The hardware as emulated

- **Memory.** The ROM at &0000; the keyboard at &3800-&3BFF (read only, the address's low bits select scan rows);
  the 1K video RAM at &3C00-&3FFF; RAM from &4000 (4K, 16K or 48K); on the Model III the printer's status and data
  at &37E8-&37E9 sit over the ROM. Addresses with nothing behind them read &FF.
- **The display.** 64 x 16 cells of 6 x 12 dots on the Model I and 8 x 12 on the Model III; the 32-column mode uses
  every other cell. A code with bit 7 set is a block graphic (2 x 3 on the Model I, 2 x 2 on the Model III); the
  Model I Level II decodes seven bits, so a code below &20 shows the glyph &40 above it. The Model I drops the
  descenders of g, j, p, q, y, the comma and the semicolon two rows (MAME's tables). White on black; the stock
  character generator has no lower-case *keyboard* (the ROM only ever makes upper-case letters).
- **The keyboard.** The scanned matrix of the 53-key Model I (rows 0-7, active high): @ A-G; H-O; P-W; X-Z and the
  arrows' second contacts; 0-7; 8, 9, : ; , - . /; ENTER CLEAR BREAK ↑ ↓ ← → SPACE; SHIFT. The arrows close their
  row-6 contact and the row-3 one, as the same key is wired to both. The Model III adds its numeric keypad's keys
  (in parallel with the main ones) and its own machine code reads the same rows.
- **The cassette port (&FF).** Bits 0-1 are the output, bit 2 the Model I's motor relay, bit 3 the 32-column mode,
  bit 6 its inverse, bit 7 the input latch. The input sets on a falling edge and is cleared by a write, exactly as
  the ROM's 500-baud reader expects. A game's sound is made by toggling bits 0-1 while the relay is off; that goes
  to `StereoSynth` as the machine's speaker.
- **The Model III's ports.** E0 the interrupt mask and status, E4 the NMI mask and status, E8-EB the UART (present
  but unconnected), EC the hardware latch (motor, 32-column mode, alternate character set), F0-F3 the FD1793,
  F4 the drive/side/density select (and bit 6, the /WAIT that paces the boot ROM's byte reads), F8 the printer.
- **The Expansion Interface.** The 37E0 latch (drive one-hot, side), the 1771 at 37EC-37EF (its registers direct,
  unlike MAME's inverted bus: the ROM's own cold start writes ordinary WD commands), the printer at 37E8. The
  ROM's cold-start test at &0696 reads the controller's status: with no disk the bus is pulled high (&FF) and BASIC
  starts; with a disk in drive 0 the status is not &FF and the ROM's own NMI loader reads sector 0 to &4200 and
  jumps. The drive-select latch powers up with drive 0 selected, as that test needs.
- **Interrupts.** Model I: the EI's 25 ms timer sets bit 7 of the 37E0 status; the FDC's INTRQ sets bit 6; both hold
  the Z80's INT until the status is read. Model III: the 30 Hz timer is bit 2 of E0 (gated by the mask), the fast
  cassette's falling and rising edges are bits 1 and 0, and the FDC's INTRQ is an NMI (E4 bit 7). The 1500-baud
  loader's /WAIT on F4 bit 6 is modelled, which keeps its two `INI`s a byte apart.

## References and licences

- Radio Shack, *TRS-80 Micro Computer Technical Reference Handbook* (2nd edition, 1982; local copy) for the Model I's
  memory map, keyboard matrix, video and cassette port.
- Radio Shack, *Model III Technical Reference Manual* (1981; local copy) for the ports, the FD1793 wiring, the video
  and the drive mechanism.
- MAME's `trs80.cpp`, `trs80_m.cpp`, `trs80_v.cpp`, `trs80_quik.cpp`, `trs80m3.cpp`, `trs80m3_m.cpp`,
  `trs80m3_v.cpp`, `trs_cas.cpp`, `trs80_dsk.cpp` and `dmk_dsk.cpp` (all BSD-3-Clause): ported for the wiring,
  the memory map, the display, the cassette signal, the quickload and the disk formats. See
  `THIRD-PARTY-NOTICES.md` and `licenses/MAME-trs80-BSD-3-Clause.txt`; the files that carry the port keep MAME's
  notice and a `Derived from:` line.
- The FD1771 variant of the shared WD1772 controller is written from the WD177X datasheet; MAME's `wd_fdc.cpp`
  behaviour is the reference for READY (bit 7 is NOT READY), FM-only operation and the 1770 step rates.
- The disk formats are rebuilt as flux through the shared FM/MFM track builders, so the controllers find ordinary
  address marks and CRCs.

## Firmware

All declared, all local-only (never committed). Checked with `sha1sum`.

| id | File | Size | SHA-1 |
|---|---|---|---|
| `trs80.level1` | `trs80_level1.rom` | 4096 | `20d75478fbf42214381e05b14f57072f3970f765` |
| `trs80.l2a` | `trs80l2_rom-a.z1` | 4096 | `e8f8f6a4460a6f6755873580be6ff70cebe14969` |
| `trs80.l2b` | `trs80l2_rom-b.z2` | 4096 | `43c538ca77623af6417474ca5b95fb94205500c1` |
| `trs80.l2c` | `trs80l2_rom-c.z3` | 4096 | `1e1abcfb5b02d4567cf6a81ffc35318723442369` |
| `trs80.chargen` | `trs80l2_mcm6670p.z29` | 1024 | `0d2cd4197d54e2e872b515bbfdaa98efe502eda7` |
| `trs80.m3a` | `trs80m3_8041364.u104` | 8192 | `257cea6b9b46912d4681251019ec2b84f1b95fc8` |
| `trs80.m3b` | `trs80m3_8040332.u105` | 4096 | `ec0a19d4b72f71e51965de63250009c3c4e4cab3` |
| `trs80.m3c` | `trs80m3_8040316c.u106` | 2048 | `6f395bba822d39d3cd2b73c8ea25aab4c4c26da7` |
| `trs80.m3chargen` | `trs80m3_8044316a.u36` | 2048 | `c52ee41439bd5e57c3b113ebfd61c951e2af4446` |

Acceptable alternates are declared too: the R/S Level II ROMs (`0e63fc11…`, `2a38e0a2…`, `6279f6a6…`), the Model III
ROM C rev B (`297dca75…`) and Network III v2 (`bef621e5…`), and the Model III Level I ROM (`f823ab6c…`, declared but
not yet used by a model).

## Controls

The 53 keys are named by their legends: `Key @`, `Key A`…`Key Z`, `Key 0`…`Key 9`, `Key Colon`, `Key Semicolon`,
`Key Comma`, `Key Minus`, `Key Period`, `Key Slash`, `Key Enter`, `Key Clear`, `Key Break`, `Key Up`, `Key Down`,
`Key Left`, `Key Right`, `Key Space`, `Key Shift`, `Key Underscore`; the tape's `Play Tape`, `Stop Tape`,
`RTZ Tape`, `Next Tape Block`, `Prev Tape Block`, `Record Tape`; and `Reset`/`Power`. The on-screen keyboard
(`.osk.trs80`) is the Model I's alphabetical layout with the machine's legends; the Model III adds its keypad row.
The default bindings type letters, digits and the punctuation; BREAK is End, CLEAR is Home, ENTER is Return, the
arrows are the PC's, and LEFT also takes Backspace.

## Settings

Sync settings: `model` (`LevelI`, `LevelII`, `ModelIII`), `expansion_interface` (Model I: 48K, the timer, the
printer and the disks), `disk_drives` (`None`, `1`, `2`), `accelerate_loaders`, `auto_tape` (the motor line runs the
deck) and `printer`. Cosmetic: `volume` (the cassette-port speaker).

## Media

- **Tape**: `.cas` (MAME's `trs_cas.cpp` signal, both the slow and the fast formats), and WAV/CSW through the shared
  tape framework. The deck is the shared `TapeDeck`; the ROM's motor relay drives it, and the loader's edge-wait and
  its two fixed `DJNZ` delays are accelerated (the tape moves on, the passes are accounted for, and the edge is
  still read from the signal): `CLOAD Magazine 79-06` loads to the same memory in 209 frames accelerated and 1,431
  in real time. Tapes recorded on the deck are written back as CSW.
- **Programs**: `.cmd` load modules (`01` data, `02` transfer address, any other record a comment), loaded into RAM
  and entered at the transfer address. *Space Raiders* reaches its title screen; *3-D Tic-Tac-Toe* runs. Programs
  that call TRSDOS's own loader (RST 28/20) need the DOS.
- **Disks**: JV1 (raw single-density sectors), JV3 (the descriptor table) and DMK (the track dump, single and double
  density), rebuilt as flux through the shared FM/MFM builders; 5.25" single-sided drives; drive sounds'
  `DriveActivity` is "5.25inch". A written disk is saved back as JV1 when its tracks are the single-density
  ten-sector layout, else as a DSK when the shared writer can.

## Tests and results

`src/cores/trs80/tests/trs80_tests.cpp` (tag `[trs80]`, local-firmware tests also `[local]`), `[wd1771]` for the
new controller variant:

- every model boots to BASIC and `PRINT 6*7` shows 42;
- the frame rate is 60 Hz;
- a run is deterministic and a savestate halfway replays it;
- the keyboard's keys are all controller buttons, and the on-screen keyboard's are too;
- the cassette-port speaker makes sound;
- `CLOAD` loads a BASIC tape, accelerated as in real time (same RAM hash, fewer frames);
- a BASIC SAVE to a blank tape loads back on a fresh machine with `CLOAD`, finds it by name with `CLOAD"T"` (`RUN`
  shows 42) and skips it with `CLOAD"X"`, on Level II and the Model III;
- a `/CMD` program quickloads;
- the Model I boots TRSDOS 2.1 from a JV3 and lists its files;
- the Model III boots TRSDOS 1.3 from a DMK;
- the FD1771's step rates, FM-only operation, ignored side bit and READY behaviour.

The `[allcores]` debugger test, `[testcore]` and the `[floppy]` device suite (114 cases) pass. The full ctest run (1,202 cases) was attempted but is too slow on this shared machine to finish here; the suites touching this work were run in one process instead (see the progress log).

## Open items

- ~~**Loading by name**~~ (resolved 2026-12-21): a tape the TRS-80 records loads back with a plain `CLOAD`, by
  name with `CLOAD"T"` on Level II and the Model III, and `CLOAD"X"` skips it. The Level II ROM parses the quoted
  name and sets up the load between its A5 sync and its first D3 header pulse (about 2.1 ms), so the first header
  bit's data pulse arrived just before the ROM reset the cassette input latch at &024C. The core cleared the latch
  on every write to port &FF, so that reset erased the pulse: the ROM read the first D3 as &53, missed the header
  and searched on through the program. On the machine the input detector holds the latch's set input through the
  audio pulse, so the short OUTSIG* reset cannot clear it; the core now keeps the latch set for the two-phase
  pulse that produced the recorded high run. The recorded bytes and pulse lengths were otherwise the ROM's own
  CSAVE (A5, D3 D3 D3, `T`, and ~128 us high with ~1.89 ms between zero-bit pulses), and a real `.cas` tape loads
  by name too.
- **Disk programs** (resolved at review, 2026-12-13): TRSDOS's file loader works (Disk BASIC loads from the TRSDOS
  2.1 disk, tested). The AIGAMES disks that failed are LDOS/NEWDOS-format data disks (32-byte directory entries, no
  system), which TRSDOS 2.1 itself reports as "DIRECTORY READ ERROR"; they need their own DOS.
- **`SYSTEM`** (resolved at review): the ROM's loader loads machine-language tapes and `/` runs them (Armored Patrol,
  tested); the earlier failure was the tapes tried, not the loader.
- **`crt_monitor`**: the picture is drawn straight from the video RAM (white on black, 366/436 virtual height for the
  right aspect) rather than through the shared beam; its signal would be the next step.
- **The Model III's parallel printer and UART** are stubs; the UART reads as empty and its registers are ignored.
- **The Model III's 1500-baud cassette** (resolved 2026-12-13): CLOAD at high speed loads fast `.cas` tapes (tested).
  The signal builder had put a cell of silence after the 7F sync, as the slow format needs after its A5; on a fast
  tape that broke the bits' run. The fast loader is not accelerated.
- **The Model 4** in Model III mode, the Model III Level I ROM, the alternate character set and the 80-column mode
  are not modelled.
- **Lower case**: the machine displays the stock generator's glyphs; a lower-case modification's ROM is not in the
  local set.

## Decisions

1. **The Model I's EI data bus is direct, not inverted.** MAME XORs the 1771's registers with &FF, but the Level II
   ROM's own cold-start loader writes ordinary WD commands (restore &03, read sector &8C) and reads the sector
   bytes into &4200; inverting them breaks both. The ROM's controller test is reproduced by reading &FF with no
   disk, and the 1771's READY bit (NOT READY) with a disk present.
2. **The Model I's cold start boots from the disk itself.** The Level II ROM's reset path at &0690 reads sector 0
   to &4200 and jumps; there is no separate boot ROM to declare. The drive-select latch powers up on drive 0.
3. **The FD1771 is a variant of the shared WD1772** (`set_1771`): FM only, 1770 step rates, no side select, and the
   2797's head-load/READY wiring because the EI's latch, not the chip, runs the motors.
4. **The Model III's /WAIT is modelled** (F4 bit 6): the boot ROM writes it after every byte and reads two bytes per
   status poll, so without it the second `INI` duplicates a byte.
5. **The .cas signal is one tape block** (the raw byte stream in MAME's encoding); the loader's acceleration moves
   the tape through its edge waits and fixed delays while the bits are still sampled from the signal.
6. **The `/CMD` parser follows the loader's own rule** (any record but 01/02 is a comment), not MAME's stricter
   table; most of TOSEC's 6,700 CMD files then load.
7. **No bezel**: the TRS-80's monitor is part of the machine and the project has no TRS-80 bezel model; the picture
   is drawn white on black, the correct aspect.
8. **The cassette input latch holds through the detector's pulse.** The Level II ROM's `CLOAD"name"` parses the name
   and sets up the load after its A5 sync, so the first D3 header bit's pulse arrives just before the ROM resets the
   input latch at &024C. A short OUTSIG* reset does not clear a latch whose set input is still active (the
   handbook's Z24 SR latch, Figure 12); the core keeps it set for the CASSOUT pulse's two equal phases, measured in
   tape T-states so accelerated loading keeps the same hold.
