# Grundy NewBrain

Core id `newbrain`: the NewBrain, begun at Newbury Laboratories as a candidate for the BBC's computer and sold by Grundy
Business Systems from 1982.

## 1. Status

Built (2026-12-23):
- **Models.** A and AD.
- **Both processors.** The Z80A and the COP420, each running its own ROM. Keys, cassettes and the display go through
  both.
- **Picture.** 40 or 80 characters a row and graphics of up to 640 dots, with the time the picture takes from the Z80A;
  50.08 Hz, with the border.
- **Display.** The AD's sixteen characters of fourteen segments, drawn below the picture.
- **Keyboard.** All its keys in the machine's rows.
- **Cassettes.** Two recorders with their motors: `.bas`, `.dat` and `.nbb` files as the machine's own signal, WAV, CSW, and
  recording. While a tape plays the machine runs eight times as fast by default, with the memory the same.
- **Printer.** On the serial socket.
- **Expansion interface.** Its 64K, its paging and the paged system in its ROMs, as an option.
- **Disk controller.** Its own Z80 with its ROM, a uPD765, two drives of 40 or 80 tracks, and CP/M 2.2.
- **Services.** Memory domains (the COP420's too), registers, Z80 disassembler, tracer and hooks, on-screen keyboard,
  tape and printer panels.

## 2. The machines

| `model` | Year | |
|---|---|---|
| `a` | 1982 | |
| `ad` | 1982 | With the display in its case |

Both have 32K of RAM and 24K of ROM. `rom` chooses among five: `1.91`, `1.9`, `1`, `series2` and `2.0`.

## 3. The hardware as emulated

- **Clock.** 16 MHz: the dots, a quarter for the Z80A and a sixty-fourth for the COP420's instructions.
- **Memory.** RAM to &7FFF, nothing at &8000, ROM from &A000. Until the power has settled, 5.6 seconds after switching
  on, the ROM at &E000 is seen everywhere.
- **Expansion.** A register for each 8K of addresses, in two sets, says which 8K of the machine's or the interface's
  memory is seen there. The picture is always read from the machine's own RAM.
- **Disk controller.** A Z80 with 8K of ROM and no RAM: above &1FFF it works in the computer's memory, for which it takes
  the bus one access at a time. The computer leaves a request there and calls through a port. The board also gives the
  computer 8K of ROM with CP/M's part. How long the bus takes to change hands is a guess. MAME says that the interface
  adds a wait to every instruction's fetch; no document confirms it, so it isn't there.
- **Interrupts.** The frame's, and the COP420's, 78 times a second.
- **COP420.** On the Z80A's bus by its MICROBUS. It scans the keyboard, lights the display one character at a time, and
  makes and measures the signal of the cassettes.
- **Picture.** The logic reads a row's characters until a zero, and what follows an empty row is graphics. It takes the
  bus for every byte: with text on the screen the Z80A loses about a sixth of its time. How long the bus takes to change
  hands isn't documented; the figure of nine clocks a line is chosen to fit programs timed on real machines.
- **Printer.** Bits made by the Z80A's program on one line. Without a printer to say it is ready, the program waits.

## 4. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md). **The COP420's only dump is bad:** bit 2 is lost in the bytes at &20A and &231. The core
mends the two, as MAME does.

## 5. Controls

"Key ..." buttons carry the keyboard's legends. Then six buttons for each recorder (`Play Tape`, `Play Tape 2`...),
`Reset` and `Power`. The COP420 looks at the keys 78 times a second, and a shift must be down before its key: hold a key
for five frames when a program types.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `ad` | |
| `rom` | sync | `1.91` | |
| `expansion` | sync | off | The expansion interface's 64K and its paged system: New Line in its menu starts BASIC |
| `disks` | sync | `0` | The disk controller, with two drives of 40 or 80 tracks; it brings the expansion interface with it |
| `printer` | sync | on | |
| `accelerate` | sync | on | Eight frames for one while a tape plays |
| `line_display` | cosmetic | on | |
| `printer_speed` | cosmetic | 9600 | What the program has set |

## 7. Media

| Slot | Files |
|---|---|
| Tape 1 and 2 | `.bas`, `.dat`, `.nbb` (a BASIC program from a disk, played as the tape of its `SAVE`), `.wav`, `.csw` |
| Disk 1 and 2 | Any image of sectors or tracks (`.td0`, `.imd`, `.dsk`, `.hfe`...): 200K, 400K and, in drives of 80 tracks, 800K |

`load`, New Line and Play; when the machine is ready again, `run`. A program with a `.dat` beside its `.bas` reads it as
it runs: put it in then, or join the two into one file, the `.bas` first.

## 8. Checked with

- **Both models** start and calculate, and so do all five versions of the ROM. Versions `series2` and `2.0` look for the
  power at another input of the status port than the others and wait for ever without it, so the core has it there for
  them. Issue 1 starts with 80 columns, black on white.
- **A benchmark** that NewBrain users have timed on their machines at 6.98 to 7.3 seconds, in the core within that.
- **Cassettes.** Programs load in real time and accelerated with the same memory, from both recorders, and the
  machine's own `SAVE` is read back. Cross Chase (TOSEC, `.bas` with `.dat`) loads its second part and plays. 2048,
  Tetris, Zot and Hat (`.nbb`, from newbrainemu.eu) load and start; they show the graphics modes.
- **The printer** prints what `open#1,8` and `print#1,"hello"` send.
- **The expansion** starts the paged system's menu, and BASIC from it with 40881 bytes free.
- **The disk controller** boots CP/M 2.2 from the six disks of newbrainemu.eu's library, of 200K, 400K and 800K; `DIR`,
  `STAT`, `XDPB` and a copy with `PIP` work, and a copied file is on the written disk.
- **Speed.** About 6 times real time in a release build. The sound is as long as the picture.

To boot CP/M: choose a disk controller in the settings and put the disk in; when the menu comes, Down twice and New Line.

To load and start a tape: wait for `READY`, about 9 seconds; `load`, New Line, Play; when the cursor is back, `run`, New
Line. With the expansion, New Line first. A program that runs past its last line without an `END` stops with `ERROR 3`,
on the real machine too as far as can be told.

## 9. Not done

- **The rest of the expansion interface**: its serial chip has nobody at the other end, and its timer, analogue inputs
  and output, sound and parallel port do nothing. No program that uses them is known here.
- **The serial line** as anything but a printer.
- **The model A's keyboard.** One source has it with other chips than the AD's; it has the AD's here.

## 10. References

- MAME `src/mame/newbury/newbrain*.cpp` (BSD-3-Clause, Curt Coder): the wiring, the keyboard. No code was taken.
- github.com/shaeon/newbrain (GPL-3.0-or-later, Shaeon): the counters of the picture and measurements. No code was
  taken.
- National Semiconductor, COP420 data sheet and COPS family user's guide.
