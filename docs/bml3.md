# Hitachi Basic Master Level 3 and S1

Core id `bml3`: the MB-6892 or Mark 5 of 1983, the last of the line that brought the first home computer with a 6809 in
1980, and the MB-S1 of 1984.

## 1. Status

Runs (2026-12-24): the Mark 5 with tapes and disks, the S1 with tapes. What was tried is in section 7.
- **Processor.** The 6809 at 1.008 MHz.
- **Picture.** 40 or 80 characters a row, up to 640x200 dots, eight colours; 400 lines interlaced.
- **Sound.** The one-bit speaker.
- **Memory.** 64K, with the switches between RAM and ROM.
- **Cassette.** 600 and 1200 baud through the ACIA: `.l3` files, WAV, CSW, and recording.
- **Disks.** The MP-1802 interface with its ROM and two drives of 320K.
- **The S1.** Its mapper, 2 MHz, planes of dots, AY-3-8910 and joysticks, with its own BASIC; `.l3b` and `.l3c` tapes.
- **Kanji.** The MP-9740's ROM, if it is there.
- **Services.** Memory domains, registers, disassembler, tracer and hooks, on-screen keyboard, tape and disk panels.

## 2. The machine

| `model` | Year | |
|---|---|---|
| `mb6892` | 1983 | Level 3 Mark 5 |
| `mbs1` | 1984 | S1, in its own mode. The Level 3 mode, in which it takes that machine's programs, isn't offered |

The MB-6890 (1980) and the MB-6891 (Mark 2, 1982) aren't offered. MAME knows the MB-6890's ROM (`l3bas.rom`, 24K, SHA-1
`a8fd6b29...`), but there is no copy of it here; the MB-6891's isn't known to be preserved.

## 3. The hardware as emulated

- **Clock.** 32.256 MHz divided by 32; 64 cycles a line, 262 and a half lines a field.
- **Picture.** An HD46505. Beside each byte of the picture's 16K lies a colour, which is written with the byte from the
  register at &FFD8, and read back into it unless bit 7 says to leave it.
- **Keyboard.** A counter looks at one key every two lines and stops at one that is pressed. The place of each key in
  its count comes from the ROM's table, with the legends as on a JIS keyboard.
- **ROMs.** Three of 8K from &A000. The PIA's port A and the registers at &FFE8 to &FFEA take them away or put RAM under
  them. The MP-1802's ROM lies over the last 2K and the vectors.
- **Disk interface.** Fujitsu's MB8866, which is a WD1791 with inverted data. Its INTRQ is read inverted at bit 6 in
  MAME and at bit 0 in Sasaji's notes; the core gives it at both.

### The S1

- **Mapper.** Sixteen registers at EFE00 give each 4K of the processor's addresses a page of a megabyte. In the system
  mode, which its BASIC never leaves, page E is always 84 and page F always EF. RAM is at 80000 (64K), the ROM at
  E0000, the Level 3's devices at EFF00.
- **Speed.** Bit 1 of &FFEB: 2 MHz, or 1 MHz, which the ROM takes to read the joysticks.
- **Picture.** Characters of their own at BC000, each with a colour, lie over three planes of dots at B0000: 640x200,
  or two pages of 320x200. Where a character's colour is 0 the dots show through. EFE28 to EFE2F give each of the
  eight colours one of sixteen; how bright the dim ones are is an estimate. From B4000 are 32K of plain RAM, whatever
  planes are selected: Mario Bros. Special keeps its shapes there. The CRTC always has 80 characters in a row.
- **Writing dots.** With EFE21 bit 3 set, a read keeps the three planes' bytes in EFE25 to EFE27, and a write puts
  them back, with the colour in EFE20 where the byte written has ones.
- **Sound.** An AY-3-8910 at &FFE4 and &FFE5, at 1.008 MHz, beside the speaker.
- **Joysticks.** A PIA at EFE40, whose bit 6 chooses between the two.

These facts come from MAME's driver, the pages on the S1 named below, and what the ROM and the programs do.

## 4. Firmware

All local only; the ids, sizes and SHA-1s are in [firmware.md](firmware.md). The character ROM's file was drawn by hand
from the screen for MAME, and MAME marks the kanji ROM as a bad dump.

## 5. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `disk` | sync | `mp1802` | The disk interface on a Mark 5, if its ROM is there; with it the machine takes a second longer to start. `both` fits it to an S1 too, whose ROM then asks for a program disk and never comes to BASIC |
| `columns` | sync | `40` | The MODE switch at the start: 40 or 80 |
| `interlace` | sync | off | The MODE switch's other choice: 400 lines in two fields |
| `accelerate` | sync | on | A playing tape goes on to the next byte as soon as the program looks for it |
| `volume` | cosmetic | 75 | The speaker |
| `music_volume` | cosmetic | 75 | The S1's AY-3-8910 |

## 6. Media

| Slot | Files |
|---|---|
| Tape | `.l3`, `.l3b` and `.l3c` (the S1's), `.wav`, `.csw` |
| Disk 1 and 2 | `.d88`, `.88d`, `.d77` and any image of sectors or tracks, 40 tracks of 16 sectors on two sides |

- **A disk** starts by itself when it is in drive 1 as the machine is switched on.
- **A tape**: `LOAD`, RETURN and Play, then `RUN`; for machine code `LOADM` and `EXEC`. The S1's
  three programs are `LOAD` and `RUN`, with the tape left playing.

## 7. Checked with

A Python model with the same devices, run on the real ROMs before the core was written: it starts with 40 and 80
columns, every key gives its character, a game loads from its `.l3`, and these disks start: Disk BASIC's utilities,
HI-Writer, the Japanese Word Processor, Insect Hunter, Submarine Treasures Pick Up, Tetris and FCG6890. The core's tests
start the machine with and without the interface, load Ascend (TOSEC, `.l3`), write a tape and read it back, start
Insect Hunter, and save and load a program with Disk BASIC.

A model of the S1 on its ROMs started its BASIC, drew lines in the right colours, and loaded and ran the three programs
of TOSEC: Nuts & Milk, "Super Mario Bros. Special" (which is Mario Bros. Special) and the first tape of Princess Tomato
in the Salad Kingdom. The core's tests do the same.

By hand with `vitrine-cli`: on the Mark 5, Ascend from its `.l3` and its WAV, and the disks of Insect Hunter, Tetris,
HI-Writer, the Japanese Word Processor and Disk BASIC's utilities; on the S1, the three programs from their files, Mario
Bros. Special from its WAV too, whose speed changes on the way, with its sound. Recordings start by
themselves: Vitrine reads what is on them.

Test ROMs of our own (`tests/roms/bml3`), one for each machine, test the memory and the switches or the mapper, every
kind of picture, the timer, the sound, the keys, and the S1's planes, two speeds and sticks without the firmware. The
kanji ROM, the cassette and the disks are left to the tests above.

## 8. Not done

- **The MP-1805** interface for 3-inch disks with its MC6843, the PSG card and the clock card. No program is known here
  that needs one of them.
- **The RS-232C** has nobody at the other end, and there is no printer or light pen.
- **The launcher's cards**: no free photograph of either was found.
- **The S1's** Level 3 mode, expansion RAM, dictionary ROM (not preserved), second AY-3-8910, mouse and OS-9 card, and
  the joystick buttons' interrupt. With a disk interface its ROM asks for a program
  disk, but no S1 disk is at hand to try.

## 9. References

- Sasaji's notes on the MB-6892. Only his documents were read, not his programs' sources.
- MAME `src/mame/hitachi/bml3.cpp` and `src/devices/bus/bml3` (GPL-2.0 or later, Angelo Salese, Jonathan Edwards,
  Christopher Edwards, Robbbert): facts. No code was taken.
- MAME `src/mame/hitachi/mbs1.cpp` and `mbs1_mmu.cpp` (BSD-3-Clause, Angelo Salese): facts.
- The notes on the S1's mapper at haserin09.la.coocan.jp.
