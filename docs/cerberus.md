# CERBERUS 2080 and 2100

**Status:** 2026-12-29. The core boots both models to CAT's prompt, takes its commands, runs programs on both
processors from the card or put in singly, and starts the 6502 and BBC BASICs. CAT, the BIOS, is written again in
C++; the picture comes from the maker's CPLD equations. Boot, commands, the mailbox, the buzzer, saves and replay
are covered by tests that need no local files, by our own test ROM, and by tests with the maker's card (they skip
when the local files are absent): see "Tests and results". Open items are at the end.

## The machines

The Byte Attic's CERBERUS 2080 (2021) is an open-hardware board with a **Zilog Z80** and a **WDC W65C02S** on one
64K of RAM, an **ATmega328P** (FAT-CAT, "CAT") as its BIOS and I/O controller working from its own flash, and two
CPLDs for the picture. The **CERBERUS 2100** (2023) is the successor: the same two processors, CAT and picture, with a
40-pin expansion slot served by a third CPLD (FAT-SPACER), 64K of RAM up to EFFF plus 2K of character memory and 2K
of video memory as dual-ported SRAMs. Only one processor runs at a time; CAT chooses which, at 4 or 8 MHz, loads the
memory, starts it, feeds it the keyboard and takes its requests through a mailbox in page 2.

The references used (all local, no network):

- **breakintoprogram/cerberus** (MIT) `@ fe34f7587e43e49838b209596e61c9dc61e3ba0f`: `cat/cat.ino`, `cat/config.h`,
  `cat/hardware.h`, `cat/fileio.h`, `cat/src/PS2Keyboard/`, `sd/` and the sources of BBC BASIC for the Z80 (zlib).
  The main reference.
- **TheByteAttic/CERBERUS2100** (MIT) `@ 56328e71c75e352f5b624a84fc5a25493b8cf233`: `CPLD_Files/*.PLD` (the CPLDs'
  equations: the picture's timing and colours, the memory selection and wait states, the clock divider), the
  `CERBERUS 2100 Hardware Manual.pdf`, and `Cerberus uSD card files/`.
- **one-headed-dog** (MIT) `@ d1abc725460372d89009af235e8d18e59e1c44f7`: a small emulator whose CAT port and
  drawing code confirmed the colour rule and the mailbox's use.
- **envenomator/cerberus2080** (GPL-3.0) `@ ff7e63b3e7c7757d1bc52e42d8edb096902a584e`: `CERBERUS_2080_BIOS.ino`, the
  2080's earlier BIOS, used as a reference for what the earlier board did (read, not copied).
- **adumont/cerberus2080** (GPL-3.0) `@ b9a48e9c85a9a475cafe64df13e39cba030268ac`: an earlier 2080 BIOS for
  comparison (`FCB0` is a bare RTI there too).
- The TOSEC programs and the programs in the other references' folders served for the processor rule below; they
  were not run.

## The hardware as emulated

### Memory and the two processors

A flat 64K: `0000-7FFF` low SRAM, `8000-EFFF` high SRAM, `F000-F7FF` character memory (256 shapes of 8 bytes),
`F800-FFFF` video memory (the screen is `F800-FCAF`; the rest is free for programs, and CAT puts the 6502's NMI stub
at `FCB0` and the vectors at `FFFA-FFFF`). On the 2100 the character and video memories are the dual-ported SRAMs;
on the 2080 they are ordinary memory in the core's model. `EFFE-EFFF` are the 2100's xmail addresses (a write to
EFFE strobes XSLC); on the 2080 they are ordinary RAM.

The same RAM is read by both processors; `M6502Variant::Wdc65C02` and the shared T-state Z80 (`devices::Z80` with a
Link) are used unchanged. CAT stops a processor (CPUGO low: its clock is not counted), resets it, chooses it
(CPUSLC) and starts it. `run` and the two BASICs poke the vectors first:

- 6502: `FFFA/B` = `FCB0`, `FCB0` = `RETURN FROM INTERRUPT` (`40`; on the 2080 model, from its earlier BIOS,
  `E6 FF 40`: `INC $FF; RTI`), `FFFC/D` = `0205`.
- Z80: `0066` = `ED 45` (RETN), `0000` = `C3 05 02` (JP 0205).

The mailbox (from `config.h`): `0200` the flag of mail from CAT to the processor and `0201` its byte (a key's
code); `0202` the flag of a request from the processor and `0203-0204` a pointer to the request's bytes. Code starts
at `0205`.

### Time

One master clock and one integer: the **25.175 MHz pixel clock**. A frame is 800 x 525 = **420,000** ticks
(59.9405 Hz; `refresh_rate()` = 25,175,000 / 420,000). The processor's clock is 8 MHz in fast mode and 4 MHz in slow
mode: 320 or 160 ticks of a 1007-tick accumulator per pixel clock (25.175 MHz x 320 / 1007 = 8 MHz). The 6502 ticks a
clock at a time (`M6502::tick()`), the Z80 a T-state at a time (`ExecuteOne()`).

CAT's 50 Hz interrupt timer (`Timer1.initialize(20000)`) is 20 ms = 503,500 pixel clocks, attached while a processor
runs. At each it pulses CPUIRQ (the processor's NMI) and, in the real firmware, sets the flag the main loop polls to
enter `messageHandler()`: so a mailbox request is picked up within one 20 ms tick, not at once.

CAT's own memory accesses are bit-banged through FAT-SPACER's shift register: one access is costed at **160 us**
(`Cat::kAccessPclk`, an estimate of Arduino's `shiftOut`/`digitalWrite` at 16 MHz; the PLD files say what form the
accesses take, not how long the firmware takes over them). Every BIOS job - a command, a key echo, the banner, a
load, `messageHandler()` - is a small script carried out one access at a time, so nothing blocks `run_frame()` and a
savestate can be taken mid-load. The delays the firmware has with `delay()` (the reset pulses of 50 ms, the jingle's
900 ms, a blocking sound's length) are counted in the same ticks.

`cls` on the whole screen (1,200 writes) costs about 0.19 s, and the start-up - 200 ms of reset pulses, 328 ms of
character definitions, the frame, the banner, the 1.25 s jingle and the second's wait - reaches the prompt after
about 3.0 s.

### The picture

From `FATSCUNK.PLD` and `FATCAVIA.PLD` (28 January 2024, the multi-colour version): VGA 640 x 480 with the standard
800 x 525 timing (line 640 visible, sync 656-752; frame 480 visible, sync 490-492). Each of 40 x 30 characters is
8 x 8 dots, each dot drawn 2 x 2 pixels, so a character cell is 16 x 16 pixel clocks and the logical picture is
320 x 240. The token of a cell comes from video memory `F800 + 40*row + column`; its glyph row is
`(line % 16) / 2`; the glyph byte's bit 7 is drawn first. The frame is drawn as it is scanned (`Video::tick()`, one
pixel clock), so a shape or a token changed between two lines shows on the lines below; the output is the 640 x 480
frame, 4:3, square pixels (`VideoView` 640 x 480, virtual 640 x 480).

Colour from the token (FATSCUNK's RED, GREEN and BLUE equations, with the unlit pixel black): white for tokens 0-7
and 32-255; for tokens 8-31, the six colours in this order indexed by `(token - 8) % 6`: green, red, blue, yellow,
cyan, magenta. Full-intensity RGB only (0 or 255 per channel).

Dual-ported memories: FATSPACER pauses a **write** to the character or video memory while the video port is reading
the same address (`PAUSECAT`, `PAUSE6502`, `PAUSEZ80`; a read is never paused). `Video::reading()` gives the two
addresses being read in the cell being scanned (video memory and character memory). A processor's write that
collides holds that processor's clock for the rest of the cell (up to 16 pixel clocks); CAT's write adds the same to
its access time. This is modelled on the 2100 only and only for the address read in the current pixel cell.

The 2080's earlier picture is not in the references as equations; the core draws it the same way as the 2100's.

### Sound

A buzzer on one pin, driven by Arduino's `tone()` on Timer2 of the 16 MHz ATmega328P: the prescaler is the first of
1, 8, 32, 64, 128, 256, 1024 that fits an 8-bit compare register, the half period is `(OCR+1)` timer ticks, and the
number of toggles is `2 * frequency * duration / 1000` (duration 0: until another tone). The actual pitch is
therefore the rounded one (e.g. 440 Hz becomes 16 MHz / (128 x 2 x 142) = 440.14 Hz). The square wave goes through
`devices::OneBitBeeper` into the core's band-limited `StereoSynth` at the pixel-clock time of the change.
`Buzzer::tick()` is that model; the BIOS uses it for the jingle, the error beeps, the key click (750 Hz, 5 ms) and
the programs' tones through the mailbox.

### CAT

Written again in C++ in `src/cores/cerberus/cat.cpp` from `cat.ino`, `hardware.h`, `fileio.h` and `config.h`, with
its messages, its screen layout (the frame of lines, the banner in the 38 columns from (2,2), its status line at row
27 and its edit line at row 29), its editor (up and down arrow, delete and left arrow
rub out, the cursor position 0..37), its command parsing (spaces only; numbers in hexadecimal; commands in any case)
and its timing:

- **Start-up:** 200 ms of reset pulses, the cleared edit line, the SD card check, `chardefs.bin` at F000 (a beep if
  it fails), the screen cleared (1,200 writes), the frame of lines, the banner, `Here we go! Hang on...`, the jingle
  (261, 277, 261, 349, 261, 349 Hz with 50, 50, 50, 500, 50, 900 ms), a second's wait, the status line and the
  edit line.
- **Commands:** `help`/`?`, `cls`, `6502`, `z80`, `fast`, `slow`, `reset`, `run`, `testmem`, `list [ADDR]`,
  `move A B C`, `basic6502`, `basicz80`, `dir` (23 entries a page, then `Press a key to scroll, ESC to stop`),
  `del FILE`, `load FILE [ADDR]`, `save A B FILE`, `0xADDR BYTE... [#checksum]`, and an unknown command's `Darn,
  unrecognized command` with the beep. The status texts, `Alright, done!`, the three beeps and the rest are the
  firmware's own strings.
- **`reset`** runs CAT's start again (the AVR's reset) with the memory and the EEPROM kept; the Reset button does
  the same. **F12** while a processor runs is `stopCode()`: the processor stopped, `chardefs.bin` reloaded, the
  screen, frame, banner and edit line put back. Any other key is written to the mailbox (the processor paused for
  those accesses), with the click.
- **Mailbox, once per 50 Hz tick, with the processor paused for the whole of it:** `01` sound that waits (duration
  is 50 ms x its word: the processor waits until the time is up), `02` load `[start word] [length word] name` into
  memory, `03` save, `04` delete, `05` open the directory, `06` next entry (length as four bytes then the name),
  `7E` sound that does not wait, `7F` reset. The mailbox's flag becomes 0 or the status code with `0x80` set;
  `loadFile` and `saveFile` have the firmware's status codes and wrap rules (a load stops when the address wraps
  to 0; a save's end below its start is `ADDRESS_ERROR`). The directory commands start at the first entry on `05`
  and end with `STATUS_EOF` (`8B` returned).
- **The SD card** is CAT's FAT file system through `devices/storage/sd_card` (`FatVolume`): names by long or short
  name, any case. The Arduino SD library the firmware uses works with 8.3 names and no long ones; this core
  accepts and lists long names too (a simplification, unverified against the hardware). Files CAT writes take a
  fixed date (it has no clock) so states replay.
- **The expansion bus** (2100): the PLD's XSLC on a write to EFFE, XBUSREQ/XBUSACK and XIRQ are not emulated:
  `xbusHandler()` does nothing and no expansion card can be attached.

### The 2080 model, and where the references disagree

From `config.h` (`config_board` 0: the 2080), `cat.ino` and the 2080's earlier BIOS:

| | 2100 | 2080 |
|---|---|---|
| Expansion bus | FAT-SPACER: EFFE xmail, XBUSREQ/ACK, XIRQ to the NMI | none; EFFE/EFFF are ordinary RAM |
| Status line | `CERBERUS 2100: ` | `CERBERUS 2080: ` |
| Empty EEPROM: processor, speed | Z80, 8 MHz (`config_default_mode 1`, `config_default_fast 1`) | the earlier BIOS came up 6502, 4 MHz; the merged CAT would say Z80, 8 MHz |
| 6502 NMI stub at FCB0 after `run` | `RTI` (`40`) | `INC $FF; RTI` (`E6 FF 40`) in the earlier BIOS (a tick counter in zero page); adumont's earlier BIOS has a bare `RTI` |
| Banner file | `icon2080.img` in the merged CAT, `cerbicon.img` on the maker's 2100 card | `cerbicon.img` in decimal text in the 2080 BIOS (a different format) |
| Dual-ported memory | writes wait on the video port (FATSPACER) | not modelled (no 2080 PLD in the references) |

Decisions taken here: the 2080 model follows the merged CAT with the earlier BIOS's defaults (6502 at 4 MHz with an
empty EEPROM) and its `INC $FF` NMI stub, so that the two boards can be told apart in a program; the banner is
`cerbicon.img`, falling back to `icon2080.img` (and the other way round on the 2080) because the merged CAT names
one file and the maker's card has the other; the 2080's picture, colours and contention are the 2100's. All of this
is unverified against a real 2080.

## Controls, settings, media, firmware

- **Model** (`model` sync setting): `2100` (default) or `2080`.
- **Controls:** `Key A` ... the PC keyboard's keys as in `agon` (with the on-screen keyboard of the `x16` style, a
  US layout), `Reset` and `Power`. `F12` is the stop key. Keys go to CAT as the PS2Keyboard library's codes
  (`PS2Keyboard.cpp`'s US key map by scan code; Caps Lock has no effect, as in that library).
- **Media:** one slot, `sd`, extensions `img` (a FAT card image), `bin` (a program for the Z80 or the 65C02), `prg`
  (a tokenised program for the 6502 BASIC) and `bbc` (a tokenised BBC BASIC listing). A card image is used as it
  is. A single program is put on a FAT32 card with the core's firmware files (`chardefs.bin`, `cerbicon.img`,
  `basicz80.bin`, `basic65.bin`, `capitan.fnt`, `help.txt`) and under a name without spaces, and the core types
  CAT's commands for it (as a user would): for a `.bin`, `z80` or `6502`, `load NAME 0205`, `run`; for a `.bbc`,
  `basicz80` and then `CHAIN "NAME"`; for a `.prg`, `basic6502`, `LOAD "NAME"` and `RUN`. What CAT saves goes back
  to the card; the media bay offers the card's image as `written()`.
- **Telling the processors apart** for a `.bin`: there is nothing in the file that says so. The rule is a
  reachable-code walk of the 6502's instruction lengths from the entry point at 0205, following jumps, calls and
  branches within the file: a 6502 program's reachable code contains no opcode the W65C02S lacks, while a Z80
  program reaches one within a few instructions. (A 6502 program that jumps into tables may reach a few; it is
  still 6502 if the walk gets 32 instructions or more and no more than one in eight is undefined.) Tried on every
  program of the references and on the maker's card and TOSEC folders:

| Program (folder) | Bytes | Walk: instructions / undefined | Verdict |
|---|---|---|---|
| `type6502.bin`, `cell6502.bin`, `basic65.bin` (card) | 30, 513, 11670 | 12/0, 144/0, 3012/0 | 6502 |
| `typez80.bin`, `cellz80.bin`, `crystalz80.bin`, `sokoz80.bin`, `forth80.bin`, `basicz80.bin` (card) | 30-19977 | 5/1, 10/2, 20/1, 2/1, 1/1, 1/1 | Z80 |
| `AlexFORTH v0.01` to `v0.06`.bin (tosec) | 4702-6490 | 56/0 to 71/0 | 6502 |
| `cerberus-bbc-basic v0.01` to `v0.04`.bin (tosec) | 16123-16938 | 1/1 each | Z80 |
| `cerberus-z80-forth`.bin, `cerbz80maze`.bin (tosec) | 16910, 3442 | 1/1, 1/1 | Z80 |
| `test.bin` (example_c-6502), `beep.bin` (example_sound), `test.bin` (test), `scrolltest.bin`, `test.bin` (exitlibtest) | 735, 709, 242, 1712, 503 | 370/0, 307/0, 115/0, 837/0, 204/0 | 6502 |
| `charset.bin` (four 2080 examples) | 2622 each | 1126/0 each | 6502 |
| `crystal.bin` (crystalmatch) | 7977 | 20/1 | Z80 |
| `test.bin` (z80test) | 94 | 3/1 | Z80 |
| our `z80.bin`, `cpu65.bin` (tests/roms/cerberus) | 353, 441 | 2/1, 192/0 | Z80, 6502 |

All 34 were named correctly. Not classified: the `chardefs.bin` files (character sets, not programs), `icon2080.img`
(the banner) and the `.hex` BIOS files of adumont's emulator (for its own machine).

### Where the sources disagree, and what was chosen

- **`cmdLoad` and the length read.** The merged `cat.ino` in breakintoprogram's tree reads the request's length
  word and never writes it back; the 2100 and its 6502 BASIC (`basic65.bin`, 24 March 2024) need the number of
  bytes read written to the request's length word at address + 2 (the firmware's own change log says "Updated load
  command - returning how many bytes was actually read", and one-headed-dog does the `cpokeW`). Without it the 6502
  BASIC set its program's end wrongly and `RUN` gave `UNDEF'D STATEMENT ERROR`. The core writes it back (two more
  CAT accesses).
- **The banner.** The merged CAT reads `icon2080.img` through `cprintFileToScreen()`, which starts a new row on
  0x0A: that file is 24 lines of 38 tokens and a 0x0A. The maker's 2100 card has `cerbicon.img`: 38 x 23 tokens with
  no 0x0A, a plain grid (one-headed-dog draws it as one). The core takes the board's own name first and draws a file
  without 0x0A as a 38-column grid from column 2, row 2; a file with 0x0A as lines. Both banners come out right.
- **`0xADDR` with commas.** The manual says bytes may be separated by spaces or commas; the firmware splits on
  spaces only. The core follows the firmware.

## Tests and results

- `vitrine_tests "[cerberus]"` (MSVC debug, 2026-12-29): 9 test cases, 1,365 assertions, all passed (the last,
  `[local]`, with the maker's card). They cover: the processor rule and cards; the debugger seeing the Z80 or the
  65C02 that CAT has started (registers, name, disassembly, an execution hook counting instructions; nothing before
  a program has run); Arduino's `tone()` pitch and length
  (`Buzzer`: 440 Hz for 1 s is 880 toggles of 142 x 128 clocks' half period; 750 Hz for 5 ms is 7 toggles and the
  return to low); both models booting to the prompt (with no card CAT beeps until one is put in); CAT's commands
  (`cls`, `6502`/`z80`, `fast`/`slow`, `0x` with its checksum, `list`, `move` and its errors); a `.bin` program on
  either processor starting by itself on either model; a card written, `written()` out as an image, read back with
  `load`, refused twice, `del` and `dir`; a state saved at frame 350 while a program spins and replayed identically
  (`check_replay`, 700 frames); the maker's `cellz80`, `cell6502` (and F12 back to the prompt), `typez80`,
  `type6502` and `cube.bbc`.
- `vitrine_tests "[allcores]"`: 26,882 assertions passed. `[binds],[presets]`: 8,810 passed. `[starts]`: 273,166
  passed. `[osk]`: 6,932 passed. `[licences]`: 81 passed. `[media]`: 530 test cases, 69,789 assertions, all passed
  (14 skipped for local data absent). `[testrom]`: the four parts of the golden test that hold the CERBERUS cases
  (parts 2 to 5) and `[testrom][allcores]` passed; the whole 24-part run was not made here.
- `vitrine-cli test-rom tests/roms/cerberus`: the four cases pass with their pinned digests. `vitrine-cli run
  --frames 600 --dump`: 10.01 s of stereo 48 kHz audio, the jingle and clicks audible in it.
- Our own test ROM, `tests/roms/cerberus/`: `z80.asm` and `cpu65.asm` (the same work on both processors: memory
  patterns and their sums, all 256 characters across the screen showing every colour, character 65 redrawn after
  eight interrupts, the blocking and the non-blocking tones through the mailbox, the directory commands, loops
  counted between two interrupts and shown as hexadecimal digits, and a key shown), with `chardefs.asm` as the
  core's own character shapes and four cases: both models, both processors. The pictures were looked at: all 256
  characters and the six colours, the redrawn character as a white frame, the loop count (`5AF3` on the 2100's Z80,
  `22C3` on its 65C02, smaller at 4 MHz on the 2080) and the key pressed.
- Pictures looked at through `vitrine-cli`: CAT's start-up screen (logo with the six coloured characters, frame,
  `CERBERUS 2100: Z80, 8 MHz`, the prompt), `cellz80` (green and black rule-30 field), the typing of a command,
  the 6502 BASIC (`CERBERUS W65C02S BASIC ... READY`) and `MAZE.PRG` running its maze, make-from-one-file cards.

## Programs tried

Run through `vitrine-cli run --core cerberus --media 0=<file>` as single programs (a card is made for each) and
looked at in their pictures, or through the tests:

| Program | Processor | What it does |
|---|---|---|
| `cellz80.bin` | Z80 | starts at once; a green and black rule-30 field fills the screen |
| `cell6502.bin` | 65C02 | runs; the picture changes as the automaton fills it (unit test) |
| `typez80.bin`, `type6502.bin` | Z80, 65C02 | start; the character of each key pressed appears (unit test) |
| `crystalz80.bin` | Z80 | `Crystal Match` title, its board of shapes, the coloured cursor keys, `Time left` and `Points` |
| `sokoz80.bin` | Z80 | `Sokoban v2.0 Cerberus` title screen with coloured lettering and level 001 of 069 |
| `cube.bbc`, `hrcube.bbc`, `life.bbc` | Z80 (BBC BASIC) | `basicz80` and `CHAIN`: the cube outline, the rotating wireframe cube, Conway's Life with `Generation: 0` |
| `MAZE.PRG` | 65C02 (6502 BASIC) | `basic6502`, `LOAD "MAZE.PRG"`, `RUN`: the random maze is drawn |
| `DEFENCE.PRG` | 65C02 (6502 BASIC) | the BASIC banner, `FILE LOADED`, `RUN`; the screen clears and is blank at 520 frames (not played further) |
| `basicz80.bin`, `basic65.bin` | Z80, 65C02 | as `.bin` they start each BASIC, as CAT's `basicz80` and `basic6502` do |

Not tried: `forth80.bin`, the TOSEC `cerberus-z80-forth` and the `.4th` files (a Forth image must be started first
and its words typed); `FONTED.PRG` and `SLIDESH.PRG` (a single program's card has no `.scr` files
beside it, and `SLIDESH.PRG` loads `c1.scr` to `c3.scr`); the `.bbc` listings that read the keyboard or need their
data files (`sort.bbc`, `animal.bbc` with `ANIMAL.DAT`, the `f-*.bbc` file tests); the TOSEC `AlexFORTH`,
`cerberus-bbc-basic` and `cerbuz80maze` files beyond the processor test above; the other 2080 example programs.
Nothing that was run failed to start.

## Decisions

1. CAT is re-written from breakintoprogram's merged cut (`fe34f75`), the only CAT source for both boards; the
   earlier 2080 BIOS (envenomator's) supplies the 2080 model's defaults and NMI stub.
2. One memory access of CAT costs 160 us (estimate). CAT's jobs are scripts of accesses so that saves can be taken
   anywhere.
3. While the user has put no card in, the machine has one of its own with the maker's files, so that it starts and BBC BASIC runs. CAT's no-card loop waits for a card to arrive and then goes on as if `SD.begin()` had found it (the hardware
   would need a reset), so that a machine created without media and then given a card works.
4. Long file names are shown and accepted by CAT's file system.
5. The banner is looked for under both names.
6. The debugger services (`Debuggable`, `Disassembler`, `Tracer`, `ExecHooks`) are offered once a processor has
   run: before that there is no processor to step (CAT is not emulated instruction by instruction). The `[allcores]`
   debugger test therefore skips a core with no media.
7. Dual-port contention is modelled on the 2100 only.
8. The 6502 BASIC (`basic65.bin`) isn't shipped: Alexander Sharikhin's part is BSD-2-Clause, but it is made from Microsoft's BASIC 2. A `.prg`
   needs it in `userdata/firmware`, or on the card. The mailbox's load command writes the number of bytes read to the request's length word, as the 2100's CAT does
   and the 6502 BASIC needs.
9. A banner file without 0x0A is drawn as a 38-column grid (the maker's `cerbicon.img`), one with 0x0A as lines
   (`icon2080.img`).

## Open items

- The 2080's picture and wait states are the 2100's; no 2080 CPLD equations were available.
- The expansion slot (XSLC, XBUSREQ/ACK, XIRQ) does nothing.
- CAT's access time and the SD card's time are estimates; no real board was timed.
- A `.prg` start types `basic6502`, waits 1.2 s, `LOAD "NAME"`, waits 0.3 s and `RUN`: tried with `MAZE.PRG`
  (the maze is drawn). `SLIDESH.PRG` needs its `.scr` files beside it, which a card made for one program does
  not have; a real card image with the maker's files has them.
- The 6502 BASIC's second `SAVE`/`BLOAD`/`BSAVE` paths and BBC BASIC's file commands were not tried beyond `CHAIN`.
- Long names in CAT differ from the Arduino SD library's 8.3 names.
