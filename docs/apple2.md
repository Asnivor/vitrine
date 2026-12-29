<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Apple II

## Status

The Apple II, II+, IIe, enhanced IIe and all four IIc ROM revisions run their original
firmware and answer BASIC input. The original II powers up in the Monitor. Enter
`E000G` and Return to reach Integer BASIC. The slot 6 Disk II card and the IIc's
built-in controller can search for a bootable disk. The original Monitor starts
slot 6 with `C600G`. The IIc has its mouse, serial ports and memory expansion, and VTech's
Laser 128, 128EX and 128EX/2 run with their own ROMs. Use Ctrl+Pause for Reset to interrupt an Autostart disk search
and enter BASIC. Disabling the Disk II card lets the II+ and IIe boot straight
to Applesoft. Real DOS 3.3 and ProDOS media boot, list their catalogs and save a
BASIC program through the Disk II bitstream.

## Machines and hardware

| Model | CPU | Default RAM | Firmware |
| --- | --- | --- | --- |
| II | NMOS 6502 | 48K | Integer BASIC and original Monitor |
| II+ | NMOS 6502 | 64K | Applesoft, Autostart Monitor, 48K main RAM and 16K in the language card |
| Pravetz 82 | NMOS 6502 | 48K | Applesoft with a Cyrillic Autostart Monitor |
| Pravetz 8M | NMOS 6502 | 64K | As the 82, with its own handling of the Cyrillic letters |
| IIe | NMOS 6502 | 128K | IIe Monitor and Applesoft, extended 80-column RAM |
| Enhanced IIe | CMOS 65C12 model of the 65C02 | 128K | Enhanced Monitor and Applesoft, extended 80-column RAM and MouseText |
| IIc | CMOS 65C12 model of the 65C02 | 128K | ROM 255, 0, 3 or 4, MouseText and built-in disk bootstrap |
| IIc Plus | 65C02 at 1.02 or 4 MHz | 128K | ROM 5, with a built-in 3.5-inch drive |
| Laser 128 | 65C02 at 1.02 MHz | 128K | VTech's ROM and Microsoft's BASIC, five versions for the first hardware and three for the later |
| Laser 128EX | 65C02 at 1.02, 2.39 or 3.58 MHz | 128K | ROM 4.5 or 6.0 |
| Laser 128EX/2 | as the EX | 128K | ROM 6.1, with a clock and a control panel |

| Franklin Ace 100, Ace 1000 | NMOS 6502 | 64K | Franklin's own ROMs (ACE 100 v2.0, ACE 1000 v2.2) |
| Unitron | NMOS 6502 | 64K | Unitron's, in Portuguese or English, with its own keyboard processor |
| Ivel Ultra | NMOS 6502 | 64K | Ivasim's, with its own keyboard processor |
| CEC-I, E, G, M and 2000 | NMOS 6502 | 64K | 64K of ROM with a Chinese screen and 256K of characters |
| TK3000 //e | 65C02 | 128K | Microdigital's, in Portuguese, with its own keyboard processor |
| Multitech MPF-III | NMOS 6502 | 128K | Multitech's MOS 1.3 or 1.1, with its own keyboard processor and an AY-3-8912 |
| Franklin Ace 2200, Ace 500 | 65C02 | 128K | Franklin's (ACE 2X00 V6.0, ACE 500 V1.0) |

The NTSC clock is 157,500,000/11 Hz. Each line has 64 CPU cycles of 14 master
ticks and one of 16. A frame is 262 lines, giving exactly 157,500,000/2,628,384 Hz
(about 59.9 Hz). The scanner computes a RAM address each cycle, including during
blanking. Unmapped CPU reads see the latest scanner byte. Each visible cell is
latched before the CPU accesses the bus, allowing mode changes during a line.

The shifter supports 40-column text, reverse and flashing video, mixed and
full-screen lo-res and hi-res, page two, and the IIe/IIc's 80-column text and alternate
characters, double lo-res and double hi-res. Hi-res includes the high-bit delay.
The dot waveform feeds the shared NTSC decoder. The monochrome modes use the
same waveform. The raster includes borders and pixel-aspect correction. The
speaker's transitions feed the band-limited stereo synth at master-clock resolution.

The language card has two 4K banks at $D000 and a shared 8K at $E000. Writes
require two odd-switch reads. The IIe and IIc add separate auxiliary read and
write selection, auxiliary zero page and stack, 80STORE and PAGE2 overrides and
internal slot ROMs. The IIc adds the $C028 ROM bank latch and the IWM mode and
status behaviour used on startup.

## The IIc Plus

`plus.h` has what the last IIc (1988) adds, after MAME's `apple2e.cpp`:

- **Disks.** An IWM on its own, an 800K drive inside (slot 5, drive 1), and a port for a second one (slot 5, drive 2) and two
  5.25-inch ones (slot 6). The MIG says which of them answers. The firmware reads a 3.5-inch sector through the MIG's 2K.
  Writing $CE40 chooses the 3.5-inch drive outside and $CE60 the 5.25-inch ones, as the ROM uses them and as
  [M.G.'s notes](http://apple2.guidero.us/doku.php/mg_notes/apple_iic/mig_chip) say. MAME has these the other way round, and finds
  no drive outside. The MIG is held in reset while the ROM's first bank is in place.
- **Accelerator.** The 65C02 runs at 4 MHz, and slows down for the slots, the speaker and the paddles as its registers
  ($C05A to $C05F) say. Hold Esc during Ctrl+Reset for the normal speed. The cache isn't modelled: everything but the I/O page
  runs at the full speed.
- **The rest** is the IIc's: mouse, serial ports and memory expansion.

Tried by eye: DOS 3.3 and ProDOS from a 5.25-inch disk; *Flapple Bird* and *Strategic Conquest* from the built-in drive; a
program saved to each 3.5-inch drive and run from there.

## The IIc's ports

`ports.h` has what the IIc and the Laser 128 have built in where a IIe takes cards, after MAME's `apple2e.cpp`:

- **Mouse.** Its movement lines, their interrupts and edges ($C040-$C043, $C048, $C058-$C05F behind IOUDIS, which the IIc's
  firmware also sets and clears at $C078 and $C079), and its button at $C063. Apple II Desktop's pointer follows it.
- **Vertical blanking interrupt**, latched at $C019 and cleared at $C070.
- **Serial ports**, two 6551s in slots 1 and 2. Port 1 has a printer; nothing is on port 2. Apple's firmware sends text with
  its eighth bit set, which the ImageWriter ignores until told otherwise by ESC Z, so ours does too.
- **40/80 switch** at $C060, and the keyboard switch.
- **Memory expansion**, 256K to 1 MB, for ROMs 3 and 4. ProDOS makes it a RAM disk, and Desktop copies itself there.

## Laser 128

`laser128.h`, after MAME's `apple2e.cpp` and `bus/a2bus/laser128.cpp`. VTech's IIc compatible of 1986 has its own ROM (32K:
the system's half, then the ports' firmware in slots like a IIe's), and these differ from the IIc:

- **Keyboard.** From ROM 4.1 the keyboard's own processor, an 8048, runs its real program: the function keys, number pad, Caps
  Lock with its lamp, repeat and the Dvorak switch are its work. It starts in small letters: press Caps Lock for BASIC. The
  first hardware's keyboard has no dump, so the IIe's encoder stands in.
- **40/80 switch.** At 40, the ROM hides its 80-column firmware and `PR#3` finds nothing. Ours starts at 80.
- **Printer.** A switch chooses the parallel port or serial port 1 (the Printer setting). Both print with `PR#1`.
- **Memory expansion** in slot 5, from ROM 4.1.
- **EX speeds.** 1, 2 or 3 held at power-on, or $C074, chooses the speed. Slots 1, 2 and 6 and a turning drive hold it at
  1 MHz, the slots for 52 ms after each access.
- **EX/2.** Hold P at power-on for its control panel: ports, mouse, boot slot, speed, date and time. Its clock (an MSM6242 at
  $C078) starts at 10:17 on 11 January 1989, not today, so that a recording plays back. ROM 6.1 chooses its bank for slot 7
  by a write to $C0ED while the drive is off, not to $CFF8 as MAME has it; without that the panel shows no clock and its
  sixth page doesn't open.

Tried by eye: DOS 3.3 and `CATALOG` on all three, Apple II Desktop with mouse and RAM disk, Choplifter, Karateka, Airheart
(double hi-res), Championship Lode Runner, and Aztec and Karateka from protected originals. Choplifter's protected
original stops at its loader on the Laser 128, though it runs on the IIe and IIc. The GEOS disk of TOSEC's set stops in the
Monitor on the IIc and the Laser alike.

## Pravetz 82 and 8M

The Bulgarian Pravetz 82 (1982) and 8M are II+ machines with Cyrillic ROMs, characters and keyboards.

- **Codes.** KOI-7: the Cyrillic capitals are 32 codes above the Latin letters they sound like. The 82 has Ю, Ш, Щ and Ч at
  the codes of `@`, `[`, `]` and `^`, and those signs 32 codes up, as AppleWin has them for that model.
- **Keyboard.** The 82's plain keys give Cyrillic; its ЛАТ keys, or their lock, give Latin. The 8M's plain keys give Latin
  and its КИР keys Cyrillic. `Key Shift` is that key and `Key Shift Lock` the lock. The machines start in Latin, which
  BASIC needs: the 82 with its lock down and the 8M with it up. МК is Ctrl. The 82 repeats a key only while RPT is held.
- **Character generator.** `pravetz82_chr.bin` (2K) and `pravetz8m_chr.bin` (8K). The 8M's has four sets: Cyrillic, Latin,
  Cyrillic again, and Latin capitals with Cyrillic ones, which is how the 82's is laid out. The core uses the last. How the
  machine changes between them isn't known. Without the chips it puts the later Pravetz 8C's Cyrillic letters into
  the II's set, and says so in a message.
- **Not built.** The 8M's Z80 board for CP/M: no description of its address decoding was found. The Pravetz 8C is an
  enhanced IIe with PAL timing, a keyboard processor whose ROM is missing and a soft switch at $C060; this core is
  NTSC only.

## The relatives

Machines by other makers that run the Apple's software. `clones.h` has their memory maps, `clone_keys.h` and
`clone_keyboards.h` their keyboards, after MAME's `apple2.cpp`, `apple2e.cpp`, `videnh2.cpp` and `ace2x00.cpp`.

- **Franklin Ace 100 and 1000** (1982): II Plus compatibles with small letters on the screen, a number pad, BREAK and PAUSE.
  The Ace 100's character ROM is undumped, so both have the 1000's. LOCK gives small letters when it is up. Their keyboard
  has no dump: BREAK sends Ctrl+C and PAUSE Ctrl+S, as BASIC takes them.
- **Unitron AP II** (Brazil): its "teclado inteligente" runs its real 6504 program. The Portuguese version shows C with a
  cedilla in place of ], BASIC's prompt included.
- **Ivel Ultra** (Ivasim, Yugoslavia, 1984): a II Plus compatible whose keyboard has a 6802. Its prompt is a full stop. With no
  disk controller it starts in its monitor (`#`), and Ctrl+Reset goes to BASIC. It starts with the Yugoslav letters where ASCII
  has brackets: TTY Lock and / choose ASCII, TTY Lock and 0 the letters again. TTY Lock with other keys types whole commands. It
  has no cassette, as in MAME, whose guess the keyboard's 4 MHz is.
- **China Education Computers** (中华学习机, 1987 on): the CEC-I (ROM 1.21, 1.1 or the factory's self test), E, G, M and 2000. In
  place of auxiliary RAM, the IIe's switches bring in ROM: more programs, and 256K of Chinese characters chosen by a register
  at $C0B0. CN goes to the Chinese screen (as `PR#3` does) and EN back; F1 to F5 choose how to type, F2 by sound: type
  `ZHONG` and a space and pick from 中盅忠钟衷终. The CEC-M has no disk controller: it is a cassette machine.
- **Multitech MPF-III** (Taiwan, 1983): a IIe with 128K and Multitech's own ROM in two versions (1.3 and 1.1), a keyboard with an 8035
  of its own that sends each character down a serial line, a keypad, function keys and `Alt` + a letter for whole words of
  BASIC (`Alt` + `P` types `PRINT`), an AY-3-8912 at C075h to C077h and a printer port. `Num Lock` turns the keypad from cursor
  keys to digits.
- **Microdigital TK3000 //e** (Brazil): a IIe whose keyboard has a Z80. Mode chooses between Portuguese and English
  characters, Prog records keys, and the accents are composed. It starts in small letters: press Caps Lock for BASIC. The dump
  of the keyboard's ROM has its address lines out of order; `in_order()` puts them right. The computer interrupts the Z80
  each time it takes a key: without that it only ever repeats the first.
- **Franklin Ace 2200 and 500** (1986): a IIe and a IIc compatible, with twelve function keys and a printer port of their own
  (`PR#1`). The Ace 2200 has more ROM at $A000. The characters setting has MouseText or the standard set.

Tried by eye: DOS 3.3's `CATALOG` on eight of them, Apple II Desktop on the TK3000 and both later Aces, printing on those two,
tapes on the Unitron, TK3000, CEC-I and CEC-M, and 16 Chinese disks of MAME's `cecflop` list on the CEC-I: CEC-DOS, a stock
market adviser, a circuit designer, a card printer, two word processors, *Conan*, *Kung-Fu Master* and *Another Bow* among them.

Not done: the Ace 2200's and 500's memory beyond 128K, slots and modem port, and the CECs' printer.

## Firmware

Keep the local dumps in `tests/data/local/firmware/apple2/` or import them in the
firmware manager. Vitrine matches each chip's hash and size. The filenames,
verified SHA-1s and requirements are declared in [firmware.h](../src/cores/apple2/firmware.h).

| Model or device | Local manifest |
| --- | --- |
| II | `apple2_341-0001-00.e0` through `apple2_341-0004-00.f8` |
| II+ | `apple2_apple2jp_341-0011.d0` through `apple2_apple2jp_341-0015.f0`, and `apple2_341-0020-00.f8` |
| II and II+ video | `apple2_a2.chr` |
| Pravetz 82 | The II+'s first four chips, `apple2_prav82_pravetz82.f0`, `apple2_prav82_pravetz82.f8`; optional `pravetz82_chr.bin` |
| Pravetz 8M | The same with `apple2_prav8m_pravetz8m.d8` and `apple2_prav8m_pravetz8m.f8`; optional `pravetz8m_chr.bin`. Both use `apple2e_prav8c_charrom.d20` for the letters meanwhile |
| IIe | `apple2e_342-0135-b.64`, `apple2e_342-0134-a.64`, `apple2e_342-0133-a.chr` |
| Enhanced IIe | `apple2e_apple2ee_342-0304-a.e10`, `apple2e_apple2ee_342-0303-a.e8`, `apple2e_apple2ee_342-0265-a.chr` |
| IIc | `apple2c_a2c.128`, `apple2c_apple2c0_3420033a.256`, `apple2c_apple2c3_342-0445-a.256`, `apple2c_apple2c4_3410445b.256`, and the 0265 character image shared with the enhanced IIe |
| Keyboard | `apple2e_342-0132-c.e12` (same dump on IIc) and `apple2e_apple2ee_341-0132-d.e12`. Declared for reference. Named keys supply the keyboard encoder's ASCII. |
| Laser 128 | `laser 128 *.bin` (860801, 860915, 2.9, 3.0, 3.3, 4.1, 4.2, 4.3), `laser 128ex v4.5 880301.bin`, `laser 128ex v6.0 890214.bin`, `laser 128ex2 rom version 6.1.bin`, the character ROM `laser 128 video rom vt27-0706-0.bin` and the keyboard's 8048, `p8048ah-1114_27-0703-00-00.bin` |
| IIc Plus | `341-0625-a.256`, with the 0265 character image |
| Franklin Ace, Unitron, Ivel Ultra, CEC, TK3000, MPF-III | as listed in [firmware.md](firmware.md), from MAME's sets of the same names |
| Disk II | `a2diskii_341-0027-a.p5` (optional slot 6 card), and `a2diskii_341-0028-a.rom`, the logic state sequencer PROM. The sequencer is optional: without it the controller keeps its approximate bit model and warns once. The IIc's IWM is out of scope. |
| Programmer's Aid #1 | `apple2_341-0016-00.d0` (optional on the original II) |

## Controls and settings

| Setting | Choices |
| --- | --- |
| Model | II, II+, Pravetz 82, Pravetz 8M, IIe, Enhanced IIe, IIc, IIc Plus, Laser 128, Laser 128EX, Laser 128EX/2, Franklin Ace 100, 1000, 2200 and 500, Unitron, Ivel Ultra, CEC-I, CEC-E, CEC-G, CEC-M, CEC-2000, TK3000, MPF-III |
| Language, CEC-I ROM, Character set | The Unitron's, the CEC-I's and the later Aces' |
| Memory | Automatic, 16K/32K/48K/64K on the II and II+, or 64K/128K on the IIe. The 64K IIe has the standard 1K 80-column card. The IIc uses 128K. |
| IIc ROM revision | 255 (default), 0, 3, 4 |
| Laser 128 ROM | Automatic (the latest), or each version |
| Character set, Keyboard layout | The Laser 128's: American or French; Standard or Alternate (Dvorak) |
| Printer | The Laser 128's: Parallel or Serial |
| Memory expansion | None, 256K to 1024K: IIc with ROM 3 or 4, IIc Plus, Laser 128 from ROM 4.1 |
| Mockingboard | On by default, in slot 4 of the II to the IIe and their compatibles (not the CECs): two 6522s and two AY-3-8913s, one heard on each side ([its README](../src/devices/bus/apple2/mockingboard/README.md)). Games that look for the card play their music on it. |
| Printer card | On by default, in slot 1 of the same machines but the Ace 2200, which has a port of its own: Apple's Parallel Printer Interface Card with a printer ([its README](../src/devices/bus/apple2/parallel_card/README.md)). `PR#1` prints; the host keeps the pages in a file. |
| Mouse card | Off by default: Apple's mouse card with its own microcontroller, in slot 4, or 5 beside a Mockingboard ([its README](../src/devices/bus/apple2/mouse_card/README.md)). |
| Hard disk card | On by default, in slot 7 of the II to the IIe and their compatibles: two hard disks for ProDOS, `.hdv`, `.2mg` or `.po` up to 32 MB, with firmware of our own ([its README](../src/devices/bus/apple2/block_card/README.md)). It can't be seen until there is a disk in it. Tried: *Total Replay* 6.1 and a game from it on the II+ and IIe, *Bad Apple*, *SIM-8800*. |
| SoftCard | On by default, in slot 2 of the same machines but the Ace 2200: Microsoft's Z80 card, with which CP/M disks start ([its README](../src/devices/bus/apple2/softcard/README.md)). Tried: CP/M 2.20, 2.20B at 44K and 56K and 2.23B at 63K, in 80 columns on the IIe; MBASIC, GBASIC, WordStar 3.0, SuperCalc, Turbo Pascal 3. |
| 80-column card | On by default, in slot 3 of the II, II+, Franklin Ace 100 and 1000 and Unitron: the Videx Videoterm ([its README](../src/devices/bus/apple2/videoterm/README.md)). `PR#3` starts it, and CP/M uses it by itself. The monitor shows the card while annunciator 0 is on and the machine is in text mode, as with the Videx Soft Switch. Tried: BASIC, CP/M 2.20, WordStar 3.0. |
| Clock card | On by default, in slot 5 (a mouse card there takes its place): a clock that ProDOS finds by itself, with firmware of our own ([its README](../src/devices/bus/apple2/clock_card/README.md)). |
| Clock start | 1987-06-15 10:00:00. The card keeps no year; ProDOS works it out from the weekday, for a few years only: 1986 to 1991 or 1993 to 1998 in the versions tried. |
| Disk II card | On by default. The IIc uses its internal controller. |
| Programmer's Aid #1 | Off by default. Optional $D000 ROM on the original II. |
| Colour | NTSC, Green, Amber, White. Cosmetic. |

Named keys and their on-screen counterparts include Shift, Ctrl, the later
keyboard's Caps Lock, Open and Closed Apple, Reset and Power. Ctrl+Pause is Reset,
Alt supplies the later Apple keys, and Backspace also binds the left arrow. Four
paddle axes and three push buttons feed the game port. Gamepad directional
controls also drive the paddles to their extremes. The timers start on $C070 and
the CPU polls $C064–$C067.

## Media and debugging

Both disk queues accept .do/.dsk (DOS order), .po (ProDOS order), .nib and bitstream
WOZ 1/2. Writeback uses the original format. Sector images require valid copies
of all sectors in each changed track. The IIc Plus's two
3.5-inch drives take 800K disks as .po, .dsk, .2mg, .woz and DiskCopy images. The media panel reports the write-protect
tab, format, drive activity and head cylinder.

The II, II+ and IIe accept WAV and CSW through the cassette input. Start the ROM
loader and press Play Tape. Record Tape captures the $C020 output as a new CSW
recording, which plays at once and can be exported through the media panel.

Tapes load by themselves (`src/host/typing/apple2_tapes.cpp`). The records on the recording are read first
(`src/devices/storage/tape/formats/apple2_tape/`): a first record of two bytes is an Integer BASIC program, one of three
bytes an Applesoft program, and any other is a part of the memory. BASIC programs are loaded with `LOAD` and `RUN`, parts of
the memory with the monitor's `R` at an address that is worked out from the bytes, or taken from a short table for the tapes
that don't show it. The game shelf gives Integer BASIC and memory tapes the first Apple II, and Applesoft's the IIe. A tape
is read eight times as fast (`accelerate`), while the picture and the sound keep their pace.

Most recordings hold their program twice, and some have lost a part of the first copy, where the ROM says `ERR`. The first
copy that is whole is loaded: RETURN is pressed during its tone. Of MAME's 248 recordings (`apple2_cass`), 214 have a script. The
others are sound only, are too damaged, or hold a part of the memory whose address isn't known. Of 21 tried, 18
loaded. *Andromeda Conquest* and *Hires Playground* are damaged in every copy, and *Gammon Gambler* wants an Apple II+ in
high resolution before it loads.

The IIc, IIc Plus and Ivel Ultra have no cassette slot. Savestates record device timing and require the
matching source media.

The debugger exposes System Bus, Main RAM, Aux RAM when fitted and the ROMs.
It supports reading and setting registers, CPU-specific disassembly, traces and
execution, RAM data access and I/O write hooks.

## Tests

`[apple2]` covers the scanner, NTSC artifacts, hi-res delay, 80-column and double
hi-res interleaving, speaker output, memory switches, all model ROM boots, typed
BASIC and state replay. Synthetic boot sectors exercise the slot 6 PROM and IIc
ROMs 255 and 4. Monitor `W` and `R` and Applesoft `SAVE` and `LOAD` round-trip audio
as CSW. The shared formats and controller have their own tests.

With the sequencer PROM, the controller reads and writes nibbles exactly as the card does, weak bits
are deterministic across a savestate, the WOZ originals still boot and DOS 3.3 and ProDOS still write.

`laser128_tests.cpp` (tag `[laser128]`) covers the mouse's lines, the memory expansion, the serial printer's eighth bit, the
slots' shared ROM, the EX's speeds, the EX/2's clock and control panel, every family's start-up title, BASIC typed through the
real keyboard processor and printed on both ports, and state replay.

`clones_tests.cpp` (tag `[clones]`) covers the CECs' ROM map, the function keys, BASIC typed on ten relatives, tapes played
back without being taken out, the TK3000's Mode key, the Ivel's TTY Lock, the IIc Plus's 3.5-inch drives and speeds, Chinese typed by sound, printing on the later Aces, and state replay.

`tests/roms/apple2/` is our own test ROM for every model, with letters and four keyboard programs of ours, so these run without
the makers' ROMs: 30 cases of RAM, language card, auxiliary RAM, soft switches, speeds, slots, interrupts, serial chip,
memory expansion, the IIc Plus's MIG and accelerator, clock, pictures and every key.

`pravetz_tests.cpp` (tag `[pravetz]`) covers the key codes, the on-screen keyboards, the Cyrillic banner, a typed line and a
Cyrillic string, state replay, and DOS 3.3 booting and `CATALOG` on both machines.

The TOSEC tests boot DOS 3.3 and ProDOS from Choplifter images. They redirect the
startup filenames in memory to reach BASIC, issue `CATALOG` and `SAVE`, and check
the exported images for the new filename. The game-entry test uses an unmodified
DOS-order copy. Local tests skip when firmware or media is absent. The registry's
debugger coverage runs through `[allcores]`.

Windows MSVC debug verification passed 16 Apple II cases with 370 assertions and
the cross-core debugger suite with 705 assertions. The headless runner also
completed 300 frames with local firmware.

## References and licences

Hardware references are Jim Sather's *Understanding the Apple II* and *Understanding
the Apple IIe*, Apple's *Apple IIe Technical Reference Manual* and *Apple IIc Technical
Reference Manual*, and Worth and Lechner's *Beneath Apple DOS*. The books remain
copyright their respective holders. The implementation is original Vitrine code, but for `ports.h` and `laser128.h`, which
are derived from MAME's `apple2e.cpp` and `bus/a2bus/laser128.cpp` (BSD-3-Clause). The Laser 128 follows VTech's *Laser
128/128EX/128EX2 User's Guide* (1989) and its ROMs.
The [WOZ specification](https://applesaucefdc.com/woz/reference2/) defines the image
container. The local firmware dumps use MAME's set layout and remain separate.
The Pravetz 82's letter positions follow AppleWin's `source/Pravets.cpp` and character bitmap (GPL-2.0-or-later). No other
AppleWin source was incorporated. The Pravetz keyboards are from photographs on Wikimedia Commons.

## Decisions

- The local `341-0016-00.d0` contains Programmer's Aid #1. Applesoft uses the five
  `341-0011` through `341-0015` chips available in the local Japanese set and
  the II+ Autostart Monitor. The IIe ROM has matching $D000–$EFFF bytes.
- The II keeps its Monitor reset behaviour. The BASIC test enters Integer BASIC
  through a Monitor command.
- The Disk II card runs the 341-0028 sequencer PROM's logic state sequencer when
  its dump is present: two ticks every CPU cycle (Q3), the ROM's own commands
  on the data register, the drive's read pulse per 1 cell, and the sequencer's
  write level per cell. Weak bits after two zero cells come from a seeded
  generator kept in the savestate. Without the PROM, or on the IIc, the controller
  keeps the older bit model: a byte hold and read acknowledgement, and sector and
  NIB cells at four CPU cycles each. The long cycle stretches Q3 too, so it also
  carries two ticks, and RWTS's 32-cycle write loop loads a byte exactly eight bit
  periods apart. WOZ
  preserves the recorded cell time for reads; writing to WOZ tracks stays
  approximate because a recorded 4 microsecond cell is not the sequencer's 8-tick
  bit.
- The shared CMOS CPU has the requested instruction set. Boot testing has shown
  no specific 65C12 versus Apple 65C02 timing difference. An Apple CPU timing
  comparison remains open.

## Open items

- Compare blanking addresses and double-resolution output
  against hardware. Expand mid-line switch and timing-sensitive software tests.
- The Disk II's logic state sequencer and weak bits now follow the 341-0028 PROM
  and the MC3470 amplifier, and the protected WOZ originals boot through it. Not
  exact yet: head settling time (the phase lines still move the head instantly),
  writing back to WOZ tracks (their recorded cell time is not the sequencer's bit
  time), and WOZ FLUX chunks, which are rejected. Extend filesystem reporting and
  IIc disk-boot coverage.
- The IIc and Laser 128: nothing is connected to the modem port. Not built: 3.5-inch drives (SmartPort, the EX/2's own),
  the Laser's expansion slot, the first Laser hardware's keyboard. Choplifter's original on the Laser 128.
- Compare the hardware
  keyboard encoder's punctuation and repeat behaviour. Verify WAV and CSW
  playback with commercial tapes. The shared cassette deck allocates a block
  description when a tape starts or changes block.
- The Pravetz character generators (`pravetz82_chr.bin`, `pravetz8m_chr.bin`), the 8M's own Z80 board and the Pravetz 8C.
- The Mockingboard's speech chips, and the card in an Apple IIGS.
- For the II to the IIe: serial and Super Serial Card, and the CP/M cards with memory of their own (PCPI's
  Appli-Card, the ALS CP/M Card). The parallel card's interrupts and switches.

## Review notes (main session, 2026-12-12)

- **The II/II+'s text was mirrored.** The II/II+'s character generator (`a2.chr`) holds each row with its leftmost
  dot in bit 6. The IIe's video ROMs hold it in bit 0, which the video draws first. The II/II+ font's seven dots
  are now turned round as it loads (`firmware.h`). Checked by eye: DOS 3.3's System Master banner on the II+ and the
  IIe, and Choplifter's title in NTSC colour.
- **Every colour was one dot out** (fixed 2026-12-22; found by comparing with the Apple IIGS core). HCOLOR 1, 2, 5 and
  6 drew orange, blue, violet and green instead of green, violet, orange and blue: the decoder's subcarrier phase was
  a quarter of a cycle late. A test now holds the four hi-res and the four single-dot lo-res colours to the names in
  Apple's manual.
