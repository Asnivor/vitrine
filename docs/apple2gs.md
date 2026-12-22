<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Apple IIGS

Core id `apple2gs`, in `src/cores/apple2gs/`. All three models start, run GS/OS or ProDOS from every medium, take
typed and mouse input, and play the software in the table below. What is missing is under [Left out](#left-out).

## Models

| Model | System ROM | Board RAM | Keyboard microcontroller |
|---|---|---|---|
| `rom00` | 128 KB, 1986 | 256 KB | M50740, `341s0345` |
| `rom01` (default) | 128 KB, 1987 | 256 KB | the same |
| `rom03` | 256 KB, 1989 | 1.125 MB | M50741, `341s0632-2` |

ROM 02 was never sold. The three differ in their firmware, in the RAM on the board, in the reset of the shadow register,
and in the shadowing of text page 2, which only ROM 03's CYA does in hardware.

A memory card of 0, 1, 2, 4 (default) or 7 MB sits on top of the board's RAM.

## Clocks

Everything is counted in periods of the 14.31818 MHz crystal (exactly 157.5/11 MHz).

- A line is 65 cycles of the Mega II (1.0205 MHz on average): 64 of 14 clocks and one of 16. A frame is 262 lines, or 312
  with bit 4 of `$C02B` set.
- The processor's own cycle is five clocks (2.86 MHz). A counter asks for a refresh every fifty clocks; the next cycle in
  fast RAM then takes ten. Cycles in ROM, in the FPI's registers and inside the processor hide the refresh. That is the
  2.5 MHz or so that programs in RAM get.
- A cycle for the Mega II (banks `$E0` and `$E1`, most of the I/O, and writes to shadowed RAM) waits for the start of the
  next Mega II cycle and ends with it.
- `$C036` bit 7 clear, or a running disk motor in a slot named in its bits 0-3, makes every cycle a Mega II one.

The processor drives the machine: each of its cycles moves time to its transfer, and the raster events and interrupts due
by then run first. The microcontroller (16 clocks a cycle), the DOC (16 clocks a slot), the IWM and the SCC catch up when
something looks at them, and at least once a line. While an oscillator has its interrupt enabled the DOC runs slot by
slot, so that the interrupt comes at its own time.

## Memory

| Banks | What |
|---|---|
| `$00`-`$01` | Fast RAM as an Apple IIe sees it: main and auxiliary, language card, I/O at `$C000`. Writes to the displays go to the slow RAM too. |
| `$02`-`$7F` | Fast RAM: the board's, then the card's. Without a card an address reads back its bank number. |
| `$E0`-`$E1` | The Mega II's 128 KB, 1 MHz |
| `$F0`-`$FF` | ROM: `$FE`-`$FF`, and `$FC`-`$FD` on ROM 03 |

The shadow register `$C035` stops each display's copy, and with bit 6 set turns the I/O and language-card space of banks
0 and 1 into plain RAM. `$C036` bit 4 shadows every bank. The bank latch (`$C029` bit 0) lets bank `$E1` reach the
auxiliary side; bit 6 lays the Super Hi-Res screen out linearly.

## Video

- **The Apple II modes**, each cell from the scanner's address in its own cycle: 40 and 80 column text with the foreground
  and background colours of `$C022`, lo-res, double lo-res, hi-res, double hi-res in colour and in black and white,
  mixed. The colours are the RGB ones the VGC makes, not an NTSC decoder's.
- **Super Hi-Res**: 200 lines of 320 or 640 pixels. The control byte of a line is read in the blanking before it, with
  its palette, so a program can change either on the line it has reached. Fill mode, and the interrupt a control byte
  asks for.
  In 640 mode the four pixels of a byte use the palette's entries 8-11, 12-15, 0-3 and 4-7.
- **The border** in its sixteen colours, as wide as the monitor shows it: six cycles each side, twenty lines above and
  below. Border, text colours and mode changes take effect where the beam is.
- `$C02E`, `$C02F` and `$C019` count as the hardware does, two cycles ahead of the picture.
- `$C019` and the vertical blanking interrupt follow the 192-line picture, in Super Hi-Res too.

The picture is 1664 by 240 for 52 cells, shown as 623 by 480.

## Interrupts

Vertical blanking and the quarter second (every sixteen frames), from `$C041` and `$C046`; the second and the scan line,
from `$C023` and `$C032`; the keyboard GLU's data and mouse; the DOC; the SCC. All are levels on one line.

## Sound

The Ensoniq 5503 with 32 oscillators, its 64 KB behind the GLU at `$C03C`-`$C03F`, and the speaker at `$C030`, whose
loudness is the GLU's volume. The setting **Sound** chooses a stereo card (default), which gives the odd channels the
left side and the even ones the right, or the machine's own output, which mixes them. Which side is which differs between
cards; this follows the majority (even right).

## Keyboard, mouse, joysticks

The keyboard and the mouse are devices on the desktop bus. The microcontroller runs its own firmware: it polls them,
translates and repeats keys, and makes Control-Reset and the control panel's Control-Open Apple-Esc.

Control names are `Key A`, `Key Return`, `Key Open Apple` and so on; `Key Reset` is the key and `Reset` presses Control
with it. `Power` switches the machine off and on. `P1 Mouse X`, `P1 Mouse Y`, `P1 Mouse Left`. The joystick port has
`Paddle 0` to `Paddle 3`, `P1`/`P2` directions that push them to their ends, and `Button 0` to `Button 3`.

By default the PC's keys are in their own places, with Left Alt as Open Apple, Right Alt as Option, Ctrl+Pause as Reset,
the first pad as the joystick, and the captured mouse as the mouse.

## Clock and battery RAM

The control panel's settings are the 256 bytes of battery RAM, kept by the host as save data (`AppleIIGS-rom01` and so
on). An empty one gets the ROM's defaults. The clock starts at midnight on 1 January 1989 at every power-on and counts
emulated seconds.

## Media

| Slot | Drive | Formats |
|---|---|---|
| `disk1`, `disk2` | 3.5-inch, 800 KB | `.2mg`, `.po`, `.dsk`, `.do`, `.dc42`, `.image`, `.woz` |
| `disk525_1`, `disk525_2` | 5.25-inch, slot 6 | `.dsk`, `.do`, `.po`, `.nib`, `.2mg`, `.woz` |
| `hard1`, `hard2` | SmartPort hard disk, up to 32 MB for ProDOS | `.hdv`, `.2mg`, `.po` |

All are written back in the format they came in. Disks are encoded and read as bits through the IWM, at the speeds of the
drives, with a WOZ's own bits and its protection. An ejection by the program takes the disk out of the slot.

The hard disks speak the SmartPort bus protocol to the ROM's own firmware, behind the 3.5-inch drives. The ROM starts only
from the first device in the chain. So with **3.5-inch drives** on Automatic, a machine switched on with a hard disk and no
3.5-inch disk has its 3.5-inch drives unplugged until the next power-on. Set it to 2 to have both; it then starts from
the 3.5-inch disk, and GS/OS finds the hard disk.

## Firmware

In `tests/data/local/firmware/apple2gs/`, or the firmware manager. Not distributable.

| File | SHA-1 | For |
|---|---|---|
| `342-0077-a` | `ff0c245dd0732ec4413a934fd80efc2defd8a8e3` | ROM 00 |
| `342-0077-b` | `e4fc7560b69d062cb2da5b1ffbe11cd1ca03cc37` | ROM 01 |
| `341-0728`, `341-0748` | `c0f4704233ead14cb8e1e8a68fbd7063c56afd27`, `c70576869deec92ca82c78438b1d5c686eac7480` | ROM 03 |
| `341s0345.bin` | `97e421f5247c00a0ca34cd08b6209df573101480` | ROM 00 and 01, the keyboard microcontroller |
| `341s0632-2.bin` | `141d18c36a617ab9dce668445440d34354be0672` | ROM 03, the same |
| `344s0047.bin` | `5a5a77c8ec45632aea1a57cd9c9257f7f6e44668` | The Mega II's characters in eight languages. **Missing here.** |
| `apple2gs.chr` | `34e2443e2ef960a36c047a09ed5a93f471797f89` | The US characters, used without the one above |

## Sources

- MAME: `apple2gs.cpp`, `apple2gs_cpu.cpp`, `apple2video.cpp`, `adbhle*.cpp`, `m740.cpp`, `m5074x.cpp`, `es5503.cpp`,
  `iwm.cpp`, `z80scc.cpp`, `macrtc.cpp`, `floppy.cpp`, `a9m0330.cpp`. All BSD-3-Clause, each header checked; what is ported
  is in `THIRD-PARTY-NOTICES.md`.
- SingleStepTests' 65816 cases (MIT).
- Apple's *IIGS Hardware Reference* and *Firmware Reference*, for the SmartPort protocol and the registers.
- Not read: KEGS, GSplus and GSport (GPL-2.0), and Clemens.

The IWM and the Z8530 are classes of their own (`iwm_gs`, `z8530gs`), to be joined with the Macintosh core's at the merge.

## Software tried

Each was run headlessly and its pictures looked at. "Original" is a WOZ image of the original disk, protection included.
Many originals take over a minute to load (Taito's about 5,000 frames), as they do from a real drive.

| Title | Medium | ROM | Result |
|---|---|---|---|
| System 1.0, 3.2, 5.0.4, 6.0.1 | 3.5-inch 2MG | 01 (5.0.4 and 6.0.1 on 03 too) | The desktop. A folder made in 5.0.4's Finder is on the written-back image |
| System 5.0.4 | the same image as a hard disk | 01, 03 | The desktop, and writes back |
| System 6.0.1 | hard disk | 00 | "GS/OS needs ROM version 01 or greater", which is right |
| DOS 3.3 | 5.25-inch DO | 00, 01, 03 | `CATALOG`, `SAVE`, and `RUN` from the written-back image |
| Apple II Desktop 1.1 | 5.25-inch PO | 00, 01 | Loads |
| Paperboy | 3.5-inch original | 03 | In play |
| Arkanoid | 3.5-inch original | 03 | Its demonstration game runs |
| Arkanoid II | 3.5-inch original | 01 | In play |
| Qix | 3.5-inch original | 01 | In play. On 00 its GS/OS asks for ROM 01, which is right |
| Rastan | two 3.5-inch originals | 01 | In play |
| Thexder | 3.5-inch original | 01 | In play (on 00, tried as far as its title) |
| Zany Golf | 3.5-inch original | 01, 03 | In play |
| Marble Madness | 3.5-inch original | 01 | In play, with the mouse |
| 4th & Inches | 3.5-inch original | 01 | In play |
| Shanghai | 3.5-inch original | 03 | The board is laid out; taking tiles not tried |
| Karateka | 5.25-inch original | 00, 01, 03 | In play |
| Championship Lode Runner | 5.25-inch WOZ | 01 | Its demonstration and first level run |
| Aztec | 5.25-inch WOZ | 01 | Up to its new-game menu |
| BuGS | hard disk 2MG | 01, 03 | In play |
| Lemmings | hard disk 2MG | 01 | In play |
| KABOOM! | hard disk 2MG | 01 | In play |
| Flapple Bird | 3.5-inch PO | 01 | In play |
| Night Driver | 3.5-inch PO | 03 | In play |
| Nucleus, Modulae, Delta, California, Megademo (demos) | 3.5-inch 2MG | 01 (Nucleus on 00 too) | Run with their raster effects and Ensoniq music |
| California Games, Gauntlet | 3.5-inch original | 01 (Gauntlet on 00 too) | Menus and character choice; not taken into play |
| Silpheed, Captain Blood, Crystal Quest | 3.5-inch original | 01 | Introduction or title |
| Tunnels of Armageddon | 3.5-inch PO | 01 | Publisher's screen; not taken further |
| Battle Chess, Tetris, Hostage | 3.5-inch original | 03, 00, 01 | Stop at the question about the manual |
| Wolfenstein 3D | hard disk 2MG, System 6 on 3.5-inch | 03 | Its window opens in the Finder; not started |
| Street Sports Soccer | 3.5-inch original | 01 | Up to its joystick prompt |
| Street Sports Soccer | 3.5-inch original | 03 | **"Unable to run SOCCER Err=$0301".** The game asks the Miscellaneous Tools for an identity of type `$4000`; ROM 03's `GetNewID` compares with exactly that value and refuses it, ROM 01's allows it. So a real ROM 03 refuses it too |
| Choplifter, Serpentine | 5.25-inch WOZ | 00, 01, 03 (Serpentine 01) | **Restart after the title.** Choplifter compares the ROM's reset routine at `$FA62` with an Apple II's and restarts when it differs, so a real IIGS refuses it too. Serpentine does the same thing on the screen; its code was not traced |

Not a title but useful: the 5.25-inch drive's write-protect line reads high while phase 1 is on, and nothing is written
then. ROM 03 waits for that line before it starts any 5.25-inch disk, and the SmartPort packets the firmware sends to the
same port would otherwise be written over the disk.

## Tests

`[apple2gs]` in `src/cores/apple2gs/tests/`; the devices' own under `[w65816]`, `[m740]`, `[es5503]`, `[adb]`,
`[applertc]`, `[z8530]`, `[iwm]` and `[apple-disk]`. Those marked "(local)" need the firmware, and some the TOSEC disks in
`tests/data/local/apple2gs/`.

## Left out

- Cards in the slots: a slot set to "Your Card" is empty. No SCSI card, no accelerator (TransWarp, ZipGS), no Mockingboard.
- The serial ports have nothing plugged in; no printer, no modem, no AppleTalk, no MIDI interface.
- The RAM disk's battery-backed cards and the ROM disk.
- A2R flux images. `.woz` images with FLUX tracks.
- 1.44 MB SuperDrives, which need Apple's own card.
- The composite output: the picture is always the RGB monitor's.
- The video overlay card and the sampler input of the sound chip (its converter reads the middle of its range).
- The prototypes (the Mark Twain, the pre-release ROMs).
