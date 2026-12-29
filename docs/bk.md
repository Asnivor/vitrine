# Elektronika BK

Core id `bk`: the Elektronika BK (Электроника БК), the Soviet Union's first mass-produced home computers, built round a
PDP-11 on one chip. The first was sold from 1985.

## 1. Status

Built (2026-12-23):
- **Models.** BK-0010, BK-0010-01 and BK-0011M.
- **Processor.** The 1801VM1 with its bus timing, its hidden carry and its timer.
- **Picture.** 256 x 256 in four colours or 512 x 256 in black and white, scrolling, the short screen, and the
  BK-0011M's two screens and sixteen palettes; 48.828 Hz, with the border.
- **Keyboard.** The flat one and the mechanical one, with Latin and Russian legends in the machines' rows.
- **Sound.** The speaker, an AY-3-8910 or a Covox on the user's port, and the cassette output.
- **Joysticks.** Two on the user's port, eight lines each.
- **Media.** Cassettes as a signal through the ROM (`.bin`, WAV, CSW), recording, `.bin` files straight into memory, and
  two disk drives (`.bkd`, `.img`).
- **Services.** Memory domains, registers, PDP-11 disassembler, tracer and hooks, on-screen keyboard, tape and disk
  panels.

## 2. The machines

| `model` | Year | CPU | RAM | ROM |
|---|---|---|---|---|
| `bk-0010` | 1985 | 3 MHz | 32K | Monitor, FOCAL and tests |
| `bk-0010-01` | 1986 | 3 MHz | 32K | Monitor and the BASIC compiler |
| `bk-0011m` | 1991 | 4 MHz | 128K | BASIC and the system's ROM, with the disk controller |

`rom` gives either of the first two the other's language: the chips fit both.

## 3. The hardware as emulated

- **Clock.** One 12 MHz crystal: a third or a quarter of it for the processor, half for the 1801VP1-037.
- **Waits.** The picture has the first half of every eight clocks of 6 MHz, the processor the second. RAM answers by
  that; ROM answers at once. The timing comes from the chips' own netlists; see the [1801VM1's
  README](../src/devices/cpu/k1801vm1/README.md).
- **Memory, 32K.** RAM to 077777, the upper half being the picture's. The monitor at 100000, three more ROM sockets
  above it. With the disk controller, 16K of RAM at 120000 and its ROM at 160000 take the place of the language.
- **Memory, 128K.** Eight pages of 16K. Page 0 is at the bottom; 177716, written with bit 11 set, puts any page at
  040000 and any page or a ROM at 100000. The system's ROM is at 140000 and the disk controller's at 160000.
- **177660 to 177664.** The keyboard's status and data, and the scroll register. Writing 177662 sets the BK-0011M's
  palette, which of its two screens is shown, and whether the frame interrupt (vector 100) comes. On the older machines
  that write is a bus error, which is how programs tell them apart.
- **177716.** The cassette's output of two bits, which is also the speaker, its motor and input, and whether a key is
  down.
- **177714.** The user's port: the joysticks when read, the first in the lower byte and the second in the upper; the AY or the
  Covox when written. The stereo Covox has a converter on each byte, as the JoyVox adapter does. That the lower one is the left
  channel is a guess. The AY has the wiring of D.
  Nerobeev and A. Sorokin's circuit, and its clock of 12 MHz / 7.
- **STOP** interrupts through vector 4.
- **Disk.** The 1801VP1-128 with two drives of 80 tracks, two sides and ten sectors of 512 bytes. Its ROM is 327 or 326. The
  SMK-512 (AltPro, 1997) has the same drives, a BIOS that the machine starts from, and 512K of memory. A word with 6 in its low
  four bits and then the layout, written to 177130, put one of sixteen pages of 32K at 100000 in one of eight ways: with the
  board's ROM, as memory throughout, or beside the machine's own.

## 4. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md).

## 5. Controls

"Key ..." buttons carry the keyboard's legends. The keys along the top, which the BK has instead of function keys, are
on the numeric keypad and the editing keys. ЗАГЛ and СТР, the two that set and clear the capitals, РУС and ЛАТ are keys
of their own. `P1 Up`, `P1 Right`, `P1 Down`, `P1 Left` and `P1 Fire` to `P1 Fire 4` are the first joystick's lines, bits 0 to
7, and `P2 ...` the second's, bits 8 to 15. Then the tape's six buttons, `Reset` and `Power`. The machines have no reset button: `Reset` is the processor's own
line.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `bk-0010-01` | |
| `rom` | sync | by model | `focal` or `basic`; the BK-0011M has its own |
| `disk` | sync | BK-0011M | The disk controller |
| `controller` | sync | `327` | `327`, `326` or `smk512` |
| `sound` | sync | `none`, BK-0011M `ay` | `ay`, `covox` or `covox-stereo` |
| `accelerate` | sync | on | Shortens the loaders' waiting loops |
| `monitor` | cosmetic | `colour` | `mono` shows all 512 dots of a line |
| `volume`, `port_volume`, `tape_volume` | cosmetic | 50, 75, 0 | |

## 7. Media

| Slot | Files |
|---|---|
| Program | `.bin`, straight into memory (not on the BK-0011M) |
| Tape | `.bin` as the monitor's own signal, `.wav`, `.csw` |
| Disk 1 and 2 | `.bkd`, `.img`: sectors only, 800K, or less |

What to type is in §8.

## 8. Checked with

- **The processor.** Random programs give the same bus cycles, at the same half clocks, as the gate-level model made from
  the chip's die, and so does the Elektronika-60's factory test of the instructions, which passes: 101,709 half clocks
  from its start to its message on both.
- **All three models** start and answer their keys. A BK-0011M looks for a disk for about nine seconds and then starts
  BASIC.
- **Programs.** All 32 `.bin` files of the TOSEC's set for the BK-0011-411 start on a BK-0010-01 and show their pictures.
- **Tapes.** Recordings of Arkanoid and Digger load through the monitor and start; Arkanoid's is about 3.4 times faster
  with the acceleration, and the memory is the same.
- **Disks.** All 45 images here were tried on a BK-0011M. 28 start: ANDOS, CSIDOS, MKDOS, OS BK-11 and what runs under
  them, among it the Insult and CSI demos and Samara. The other 17, "AO-DOS Best" and most of "AO-DOS Collection", are
  disks without a system: the first have no program in their first sector, and the program of the others looks for a file
  `B11-LOADER` that isn't on them. ANDOS and MKDOS also start on a BK-0010-01 with the controller.
- **Speed.** 19 times real time or more in a release build. The sound is as long as the picture.

- **The SMK-512.** *BK-Portal*, *Zak McKracken* and *Maniac Mansion* (all 2026), which need its memory, start on a BK-0011M, and
  ANDOS starts from it on a BK-0010-01 too. ROM 326 starts ANDOS on both.
- **The user's port.** *The Goonies* (GRF, 2023) and the music disk *Forgotten AY* (KUVO, 2023) play on the AY, the player of the
  CSI Covox disk on the Covox, and *Pong Charged* (Manwe, 2021) on the Covox while the joystick alone works its menus and its
  game. They come from github.com/kalininskiy/bk-catalog. *Cybernoid*'s disk has an MKDOS that shows drive A's directory.

### What to type

- **A `.bin` program** starts by itself. The BK-0011M has no slot for one.
- **A disk** starts by itself on a BK-0011M, and on any of them with the SMK-512. On the others, with the usual controller: `S160000`, Enter.
- **A tape** is loaded by the monitor, since BASIC's `BLOAD` finds only names of six letters and `.BIN`. In BASIC type
  `MO`, in FOCAL `P M`, and Enter; then `M`, Enter, the name as it is on the tape, small letters too (the key СТР), Enter,
  and Play. If the program doesn't start itself, `S` and Enter start it. A `.bin` file in the tape slot has its file's
  name in capitals.

## 9. Not done

- **The BK-0011** (without the M), whose ROMs aren't here.
- **Other disk controllers:** the ROM 253, the SMK-64 and the A16M; the SMK-512's hard disk, whose registers are there but
  find no drive.
- **Files taken out of a disk** without their address (`.cod`, `.ovl` and others in the TOSEC's sets): they can't be
  placed in memory without the system they belong to.
- **The mouse, the printer and the serial line.**
- **RESET** doesn't restart the picture's counters as it does on the real machine.

## 10. References

- github.com/1801BM1/k1801 and /cpu11 (CC-BY 3.0): the chips, recovered from their dies. Read, and run, for facts. No
  code was taken.
- MAME `src/mame/ussr/bk.cpp`, `bk_m.cpp` and `src/devices/machine/1801vp128.cpp` (BSD-3-Clause, Miodrag Milanovic and
  Sergey Svishchev): the wiring and the palettes. No code was taken.
- Y. Zaltsman's book on the BK's architecture and assembly language: the times of instructions.
- L. Radchenko's book of 1990: the signal on the cassette.
