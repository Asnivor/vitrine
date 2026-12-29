# NEC PC-88VA

**Status: V3 mode built.** Core `pc88va`, two models. What is open is in section 9.

The PC-88VA (1987) is NEC's 16-bit successor to the PC-8801, with a mode that runs that machine's programs. Its own mode,
V3, has 65,536 colours, hardware sprites and a graphics processor. It is a core of its own because nothing in V3 mode
is a PC-8801's but the keyboard matrix and the disk unit.

## 1. The machines

| Setting value | Machine | ROMs |
|---|---|---|
| `va2` | PC-88VA2 (1988). The VA3 is the same with a third drive, and has no ROMs of its own here | Required |
| `va` | PC-88VA (1987) | Optional: needed for that model |

Both have a uPD9002 at 7.9872 MHz, 512 KB of RAM (640 KB with the expansion that some games ask for), 256 KB of
graphics memory, 64 KB of text memory and two 5.25-inch 2HD drives. The VA came with a plain YM2203 and took the Sound
Board 2 (YM2608) that the VA2 has built in; the core gives both the YM2608, which plays everything written for the
YM2203.

## 2. Sources and licences

| Source | Used for | Licence |
|---|---|---|
| MAME `src/mame/nec/pc88va.cpp`, `pc88va_v.cpp`, `pc88va_sgp.cpp`, `pc88_kbd.cpp` | Memory map, ports, the video processors, the graphics processor's commands, the keyboard | BSD-3-Clause (Angelo Salese; each header checked) |
| The machine's own ROMs, disassembled | The start, the clocks and addresses the BIOS gives the processor's own devices, the screens' timing tables | Read as documentation |
| NEC, V50 and uPD71071 data sheets | The devices on the processor's chip | Read as documentation |

No code came from M88, fmgen or any other emulator of the PC-8801 family.

## 3. Memory

| Address | Contents |
|---|---|
| 00000-7FFFF or 9FFFF | RAM |
| A0000-DFFFF | A window, by bits 8 to 11 of port 152: 1 text memory (64 KB, with nothing behind it), 4 graphics memory, 8 the kanji ROM, 9 the 8-dot characters, the 16 KB of user characters and the memory switches, 12 and 13 the dictionary |
| E0000-EFFFF | ROM 0, one of its banks (bits 0 to 3) |
| F0000-FFFFF | ROM 1, one of its two banks (bit 4) |

The memory switches are 32 bytes at 11FC0 in window 9. A battery keeps them, and ports 198 and 19A lock and unlock them.
They are the core's battery-backed memory.

**Waits.** The processor waits one clock for the video memories. That is a guess: NEC's figure isn't known.

## 4. Ports

| Port | Device |
|---|---|
| 00-0F | Keyboard matrix, as the PC-8801's |
| 10, 40 | The calendar's lines, the mouse's strobe, the vertical blanking |
| 30-32 | Switches (from the memory switches); 32 also masks the sound chip's interrupt |
| 44-47 | YM2608 |
| FC-FF | The 8255 between the processor and the disk unit |
| 100-13F, 200-27F, 300-33F | Graphics screens, their strips, the priorities and masks, the palettes |
| 142, 146 | The text and sprite processor: command and parameters |
| 14C-14F | A character's dots |
| 150, 152-153 | The mode switch, the memory map |
| 184, 186 | The second interrupt controller |
| 190, 198, 19A, 197 | Start-up flag, memory switches' lock, keyboard repeat |
| 1A8 | The interval timer: 120, 60, 30 or 15 Hz |
| 1B0-1BA | The disk controller when the processor has it to itself |
| 1C1 | The keyboard's codes |
| 1C9-1CF | 8255: switches and the beeper's gate |
| 500-507 | The graphics processor |
| 510-5A3 | How graphics memory is written: the four planes' or the single plane's logic |
| FFF0-FFFF | Where the processor's own DMA, interrupt, timer and serial controllers are, and which are on |

## 5. Interrupts

First controller: 0 timer, 1 keyboard, 2 vertical retrace, 7 the second controller. Second: 0 (8) graphics processor,
3 (11) disk, 4 (12) sound, 5 (13) interval timer.

## 6. Picture

A line at a time: text (which can be split into strips), 32 sprites, and two graphics screens of up to four strips with
1, 4, 8 or 16 bits to a dot. Six layers of priority put them together. The BIOS sets 440 lines at 24.83 kHz (56.4 Hz)
with 400 shown, or 260 at 15.98 kHz with 200.

## 7. The graphics processor

It reads a list of commands from memory (set colours and areas, copy, repeat a pattern, fill, draw a line, scan). The
core does the whole list when it is started, and holds the busy flag, and the interrupt at the end, for as long as it
estimates that the work takes.

**Guesses:** two of the processor's clocks a word; that a line is drawn solid, without the pattern that the command's
other registers may give; the second half of the kanji ROM (JIS rows from 50h), whose layout isn't known: those
characters are blank.

## 8. Disks

Each drive takes D88, FDI, XDF, HDM and raw images. Two owners share the drives: the processor, through the controller
at port 1B8, and the disk unit's own Z80, as on a PC-8801. They are one pair of drives, though the core keeps a copy for
each: when port 1B0 changes hands, the motors, speeds, heads and turn go across with them (`Disks::hand_over`).

The unit has a ROM of its own (`vasubsys.rom`). It is the PC-8801MA's with a new command loop at 172E, which knows two more
commands. At power-on the VA's main ROM sends 25h and waits, without a limit, for two bytes: the drives' density bits, laid
out as in port 1B2, and whether the motors are turning (E000:60CD in the VA2's ROM). From then on the unit refuses its disk
commands. When the main ROM gives the drives back it sends 26h and the same two bytes (E000:708F). The motors are turning
at the hand-over, which the main processor counts on.

The PC-8801MA's ROM can stand in for it, but knows commands below 25h only. `Disks` adds both to its copy of that ROM, in the
free space at 1FC0. It answers 25h with two zeros, after which the main ROM starts the motors and sets the density itself.
*Sorcerian* needs the VA's own: it stays black with the MA's.

## 9. What was run, and what is open

Seen in pictures on the PC-88VA2:

| Software | Seen |
|---|---|
| PC-Engine (NEC's disk system) 1.1 | Its prompt; `DIR`, `COPY` to the same disk, and `BASIC`, which starts N88-Japanese BASIC 3.1 |
| NEC's two demonstrations | Running, with a 65,536-colour photograph scrolling |
| UPO | In play |
| R-Type | Its opening, from both of its disks |
| Shanghai, Tetris, Balloon Breaker, Boomer, Olteus, Hare Hare, Hati in the Sky | Title or opening |
| Abunai Tengu Densetsu, D.P.S, Cresmoon | Title, title, and its maker's screen. They are for the X68000 as well, whose disk is A: the disk marked B goes in this machine's drive 1, and A in drive 2 |
| Fray, Illusion City, Xak II, Animeframe | Start or setup menus, the last its editor |

**To load.** A disk goes in drive 1 before the machine is switched on, and starts by itself. A disk without a system on it
needs a PC-Engine disk to start from, then `BASIC NAME.BAS` or the program's name.

Not running:
- **Famista** stays black, though its program runs. **Sorcerian** needs the machine's own disk unit ROM (section 8).
- **Rance 2** stays at a cursor: all six disks of the local copy have the X68000's boot sector ("Hudson soft 2.00", in
  68000 code).

Open:
- The V1 and V2 modes, which run the PC-8801's programs: the processor's Z80 mode isn't there.
- The guesses in sections 3 and 7.
- The table is of the VA2. On the PC-88VA the PC-Engine disk (which calls itself 1.05 there), UPO in play and Tetris
  were seen. Shanghai crashed there until the 192 KB behind the text memory stopped answering: BASIC 3.0 had
  counted it as RAM. With that put right it was seen in play.
- **Abunai Tengu Densetsu crashes on the PC-88VA** (it runs on the VA2). After BASIC 3.0 has started, a ROM routine
  called through E000:002A returns to 34C0:0006, where there are only zeros by then. The cause isn't known.
