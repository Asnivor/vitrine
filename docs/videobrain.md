# VideoBrain Family Computer

Core id `videobrain`: the VideoBrain of 1977, an F8 with its own video chips, a flat keyboard, four joysticks and programs on
cartridges.

## 1. Status

Working: its cartridges run. What is here:
- **Model.** The one there was, the Model 101.
- **Picture.** The UV201 and UV202: sixteen objects read from memory line by line, in sixteen colours.
- **Timing.** The CPU on its own crystal, waiting for its turn on the video chip's bus.
- **Sound.** The two bits that the processor drives.
- **Controls.** The keyboard with its MASTER CONTROL key, and four joysticks with a button each.
- **Cartridges.** Plain ones and four boards with more ROM or RAM.
- **Expander 1.** Its processor runs its own ROM and works two cassette recorders.
- **Services.** Memory domains, registers, F8 disassembler, tracer and hooks, on-screen keyboard.

## 2. The machine

4K of ROM with the programs named on the keys (text, clock, alarm and colour), and 1K of RAM.

## 3. The hardware as emulated

- **Clocks.** The picture runs at 3.5795 MHz. The F8 has its own crystal, halved to 2 MHz, so the two drift as in the machine.
- **Memory.** ROM at &0000, on the CPU's side of the bus. The video chip's registers at &0800, the expansion socket at &0900, the
  RAM at &0C00, the cartridge at &1000, the second ROM at &2000 and the rest of the cartridge at &3000 are on the video chip's
  side: the CPU gets there only between the picture's reads.
- **F8** (`src/devices/cpu/f8/`) with a 3853 (`src/devices/io/f3853/`) for the interrupts and the timer.
- **UV201** (`src/devices/video/uv201/`): the objects, their sizes and colours, the frozen beam counters and the interrupt at a
  chosen line.
- **Joysticks.** Eight potentiometers, each timed by how long a capacitor takes to charge.
- **Expander 1**, on the ACCESSORY socket. An MK3870 (an F8 in one chip) at 1.79 MHz with 2K of ROM. The console speaks to it a
  bit at a time over two lines, bits 5 and 6 of its port 1, and a third line is the console's external interrupt. The box starts
  and stops the two recorders, writes and checks the records (500 baud, with a CRC) and has a printer's and a modem's socket, on
  which nothing is plugged here.

## 4. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in [firmware.md](firmware.md).

## 5. Controls

"Key ..." buttons carry the keyboard's legends. SHIFT is a switch: the programs keep it on until it is pressed again. On the
host, NEXT is Enter, BACK PageUp, PREVIOUS Home, SPECIAL End, ERASE Backspace, `?` the `/` key and MASTER CONTROL Insert. MASTER
CONTROL is the way back to the machine's own menu. `P1 X` and `P1 Y` are the first joystick's axes, which `P1 Up`, `Down`, `Left`
and `Right` push to their ends, and `P1 Button` its button. Then `Reset` and `Power`.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `101` | |
| `expander1` | sync | on | the Expander 1, if its ROM is there |
| `volume` | cosmetic | 60 | |

## 7. Media

| Slot | Files |
|---|---|
| Cartridge | `.bin`, `.rom` |
| Cassette (PLAYBACK) | `.wav`, `.csw` |
| Cassette 2 (RECORD) | the same |

To save, press RECORD on the second recorder (`Record Tape 2`, or Record in the tape panel, which puts in a blank tape) before the
program writes; to load, put the tape in the first one and press PLAY. The box starts and stops both. Every record has a leader of
about ten seconds. The tape panel shows PLAYBACK once a tape is in it, and RECORD otherwise.

A cartridge starts by itself. The boards with more ROM or RAM (*Timeshare*, *Money Minder*, *Information Manager* and
*Computational Language*) are known by their size and contents.

## 8. Checked with

All 18 cartridges of MAME's software list were started. *Tennis*, *Gladiator*, *Checkers*, *Blackjack*, *Lemonade Stand*, the
demonstration and the built in text program were played or used; *Tennis* and *Pinball* have sound. Exceptions:
- *Timeshare* shows nothing: it wants a modem on the Expander 1.

*Information Manager* says `I/O ERR` without the Expander 1. With it a database of one record was written to a tape in RECORD, and
read back on another machine from PLAYBACK (2026-12-29).

Everything stood 27 dots to the right of where it does now, as in MAME, which cut words at the right edge. The place of the
first dot is taken from the software: *Tennis* has a net in the middle of its court. No measurement of a real machine was at
hand.

Speed: 9 to 14 times the machine's.

Tests: `[videobrain]` (`src/cores/videobrain/tests/`), those marked "(local)" with the firmware: the cartridge boards, the
start, cartridges, states and replay; `[f8]`, `[f3853]` and `[uv201]`.

Our own test ROM, `tests/roms/videobrain/`, runs without anyone's firmware (`[testrom]`):
the RAM and scratchpad, the UV201's objects, zooms and lists, three tones, the interrupt and timer loops, every key, the joysticks.

## 9. Open items

In the issue tracker, under [`core: videobrain`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+videobrain%22).

## 10. References

- MAME `src/mame/vidbrain/vidbrain.cpp`, `uv201.cpp`, `src/devices/cpu/f8/f8.cpp`, `src/devices/machine/f3853.cpp` and
  `src/devices/bus/vidbrain/` with `expander1.cpp` (BSD-3-Clause, Curt Coder, hap, Juergen Buchmueller, Frank Palazzolo): the wiring, the chips and the
  boards.
- *Expander 1 Owner's Handbook* (VideoBrain Computer Company, 1978): the recorders, the format and the sockets.
