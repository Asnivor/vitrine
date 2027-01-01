# PK-01 Lviv

Core id `lviv`: the PK-01 Lviv (ПК-01 «Львів»), a home computer designed at the Lviv Polytechnic in 1986 and made there
from 1987.

## 1. Status

Built (2026-12-22):
- **Models.** The production machine with either of its two ROMs, and the prototype of 1986 with its own.
- **Picture.** 256 x 256 dots in four colours at a time, 320 lines and 48.83 Hz, with the border a television shows (260
  x 288).
- **Timing.** The CPU at 20/9 MHz, and the waits a program in RAM meets.
- **Keyboard.** All its keys, with Latin and Cyrillic legends, in the machine's rows.
- **Sound.** The speaker, from the tape output bit and its gate; the cassette output is a second volume.
- **Joystick.** As *Storm* draws its circuit before it starts.
- **Tape.** `.lvt` and `.lvr` files as BASIC's own signal, WAV and CSW; recording. Loads are accelerated by default, with
  the memory the same as in real time.
- **Services.** Memory domains, registers, 8080 disassembler, tracer and hooks, on-screen keyboard, tape panel,
  printer.

## 2. The machines

| `model` | Year | ROM (`rom`) | |
|---|---|---|---|
| `pk-01` | 1987 | `1`, `2` | Starts in BASIC |
| `prototype` | 1986 | `p` | Starts in its monitor: F3 enters BASIC |

Both have 48K of RAM, 16K for the picture and 16K of ROM.

## 3. The hardware as emulated

- **Clock.** One 20 MHz crystal. The CPU (KR580VM80A) takes a ninth of it, a dot a quarter.
- **Memory.** RAM to &BFFF and ROM from &C000. With port C's bit 1 low, the picture's 16K is at &4000 and the RAM of
  &8000 also at &0000. After a reset the ROM answers everywhere until the first write to a port.
- **Waits.** RAM is shared with the picture in turns of 16 clocks. An access waits for the CPU's turn: two to four
  states, by where it falls. ROM has no waits, and a port has one.
- **Picture.** A line is 320 dots and a frame 320 lines, so 64 us and 48.828 Hz. A byte is
  four dots, its halves the two bits of each. The seven low bits of port B set the four colours through the gates of the
  schematic.
- **First PPI (&C0).** Port A the joystick's lines and printer data, B the palette and the sound's gate (bit 7),
  C the tape output and speaker (bit 0), the memory page (1), the tape input (4), printer strobe (2) and the joystick
  (7). The printer is always ready.
- **Second PPI (&D0).** The keyboard: eight lines on port A read at B, four on the low half of C read at the high half.
- **Joystick.** Right, up, left, down and fire join port A's bits 0 to 4 to one wire with a pull-up, through diodes. A
  line driven low pulls it down where its contact is closed. MAME has the levels the other way round and up, down, right
  and left in that order; *Storm*'s drawing and code say otherwise.
- **Tape.** A 1 is two waves and a 0 one, with half waves of 306 and 629 us.

## 4. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md).

## 5. Controls

"Key ..." buttons carry the keyboard's legends. On the host: F0 to F5 and the three colour keys are on the numeric keypad,
because the F-keys are Vitrine's own; ВК is Enter, ЗБ Backspace, СТР (clear) Delete, ПС End, РУС PageDown and ЛАТ
CapsLock. `P1 Right`, `P1 Up`, `P1 Left`, `P1 Down` and `P1 Fire` are the joystick. Then the tape's six buttons, `Reset`
and `Power`.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `pk-01` | |
| `rom` | sync | by model | The ROM's version |
| `joystick` | sync | on | |
| `accelerate` | sync | on | Shortens the loader's waiting loops |
| `volume`, `tape_volume` | cosmetic | 50, 0 | |

## 7. Media

| Slot | Files |
|---|---|
| Tape | `.lvt`, `.lvr`, further parts `.lv0` to `.lv5`, `.wav`, `.csw` |

Machine code: `BLOAD"",R`, Enter and Play. BASIC: `CLOAD""`, Enter, Play, then `RUN`.

**A game in parts** (`game.lvt`, `game.lv0`, `game.lv1`...) goes in as one tape when any of its files is inserted, the
parts one after another. Vitrine stops the tape after the first part, waits for its picture, presses Enter and plays on,
since most first parts aren't listening yet when the second would come. With a part put in by itself, press Play when the
game asks for it.

**The `.lvr` files** are BASIC programs that use commands (`CLS` with an area, `DRAW` with colours) which BASIC gets from an
extension, and stop with an error without it. There are two of them: `rashir.lvt`, at &A000, and `rashir2.lvt`, at &0300,
which reads the keyboard with `FRE(8)` too. Keep both in the game's folder. Vitrine then puts the right one before the
program and loads it first: the second for a program that has `FRE(8)` in it, the first for the others (*Tomat* stops with
an error under the second). *Fruct* brings its own extension as one of its parts.

## 8. Checked with

From the software list's files, each loaded from tape by BASIC's own command.

| Program | Result |
|---|---|
| Xonix, Digger, Pacman | Play from the keyboard; Xonix and Pacman with sound |
| Storm | Plays from the joystick in all four directions, with fire and sound |
| Bear, Cave, Ali Baba, Bulbul, Jump 2, Snake, Popcorn, Castle, Chess | Start and show their game |
| All 253 `.lvt` and `.lvr` files | All but Digger 2 and 3 load; looked at as pictures, not played |
| The 58 games in parts | All load their parts from one tape and reach their game, menu or instructions |
| Klad, Almazy, Piton, Tomat, Mars 3 | Start with the extension; Almazy, Klad and Mars 3 show their game |

Digger 2 and Digger 3 in the list are files of another format, and are refused.

Tests: `[lviv]` (`src/cores/lviv/tests/`), those marked "(local)" with the firmware: the recordings' signal, parts joined, BASIC
calculating on all three ROMs, the picture's timing, loads in both speeds, a program saved and loaded back, a game started
from tape, states and replay for both models.

## 9. Open items

In the issue tracker, under [`core: lviv`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+lviv%22).

## 10. References

- MAME `src/mame/ussr/lviv.cpp`, `lviv_m.cpp`, `lviv_v.cpp` and `src/lib/formats/lviv_lvt.cpp` (BSD-3-Clause, Krzysztof
  Strzecha): the wiring, the palette, the keyboard and the recordings' layout. No code was taken.
- Emu80 v4 (GPL-3.0-or-later, Viktor Pykhonin): the CPU's clock and the lengths of its waits. No code was taken.
- *Storm* (`storm.lvt`): the joystick's circuit.
