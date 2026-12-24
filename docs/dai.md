# DAI Personal Computer

Core id `dai`: the DAI Personal Computer of Data Applications International, Brussels (1980), and the same machine as
Indata sold it from 1982.

## 1. Status

Built (2026-12-23):
- **Picture.** All its modes, a line at a time from the list in RAM: 88 to 528 dots, characters of 11 to 66 columns, four
  or sixteen colours, in the 52 us and 288 lines a television shows.
- **Timing.** The CPU at 2 MHz with the waits it meets in RAM.
- **Sound.** The 8253's three voices and the noise, in stereo as the board mixes them; the cassette output is a second
  volume.
- **Keyboard**, with an on-screen one in the machine's rows, and two sets of paddles.
- **Tape.** `.dai` files as the ROM's own signal, WAV and CSW; recording. Loads are accelerated by default.
- **Services.** Memory domains, registers, 8080 disassembler, tracer and hooks, tape panel.

## 2. The machines

| `model` | Year | |
|---|---|---|
| `dai` | 1980 | |
| `indata` | 1982 | Another badge and other keys |

Both have BASIC V1.1, the only version whose ROMs were found, and take 8K to 48K of RAM (`ram`).

## 3. The hardware as emulated

- **Clock.** The board has an 18 MHz crystal: a ninth for the CPU and a sixteenth for the memory's turns. A line is 64 us
  and a field 312.5 lines.
- **Memory.** RAM from &0000, 8K of ROM at &C000, 4K of 16K at &E000, 256 bytes for the stack at &F800. From a reset until
  the CPU first gives an address above &8000 the two highest address lines are inverted, which starts the ROM.
- **Overflow.** A push to &F000 to &F7FF interrupts, by which BASIC hears of a full stack.
- **Picture.** The hardware reads a list downwards from the top of RAM: two control bytes for a strip of lines, then its
  words. A control byte can also change one of the four palette registers. A character is drawn with the colours of the
  word after its own, and the ROM's cursor counts on it.
- **Sound.** Three square waves and a noise, each with sixteen volumes. The first voice is on the left, the third on the
  right, the second and the noise in the middle.
- **TMS5501.** The keyboard's lines, the timers, the serial port and the interrupts.
- **Outside bus.** An 8255; nothing is connected.

## 4. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md).

## 5. Controls

"Key ..." buttons carry the keyboard's legends. `P1` and `P2` are the two sets of paddles, whose first two are also the
directions of a stick. Then the tape's six buttons, `Reset` and `Power`.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `dai` | |
| `ram` | sync | 48 | In K |
| `paddles` | sync | on | |
| `accelerate` | sync | on | Shortens the loader's waiting loops |
| `volume`, `tape_volume` | cosmetic | 50, 0 | |

## 7. Media

| Slot | Files |
|---|---|
| Tape | `.dai`, also as `.bas`, `.bin` and `.tab`; `.wav`, `.csw` |

The title page waits for a key. Then:

- **BASIC programs** (`.dai` files that start with 0): `LOAD`, Enter, Play, then `RUN`.
- **Machine code** (1): `UT`, then `Z3` and `R`, each with Enter, and Play. `B` goes back to BASIC. If the file goes to
  &029B and has a BASIC program in it, `RUN` starts it. Another is started from the utility at its own address: `G9C5` for
  Asteroids. The file's type and name are printed when it is found.

The game shelf types these by itself, but for the `G`, whose address isn't in the file.

## 8. Checked with

| Program | Result |
|---|---|
| Cobra, Driver, La cage aux Androïdes, Alien, Morpion (a recording) | Load with `LOAD` and run; Cobra looked at in play, with its sound |
| Acrobates, Breakout | Load in the utility, then `RUN`; Acrobates looked at in play |
| Asteroids | Loads in the utility and starts with `G9C5` |
| Dai Runner, first part | Loads; stops with "OUT OF STRING SPACE", with `CLEAR 5000` before it too; not explained |

Tests: `[dai]` (`src/cores/dai/tests/`), those marked "(local)" with the firmware: the picture's modes, BASIC's answers,
the paddles, a `.dai` file loaded accelerated and not, states and replay. `[dai_tape]`'s tests are with the tape format.

## 9. Not done

- **AM9511.** The mathematics chip, an option BASIC uses if it is there.
- **Disk drives** and other cards on the outside bus, and the serial port's printer.
- **Dai Runner**, above.

## 10. References

- *DAI Personal Computer Reference Manual* and the machine's circuit diagrams (Data Applications International, 1980).
- MAME `src/mame/dai/` (BSD-3-Clause, Krzysztof Strzecha, Nathan Woods): the memory map, the modes, the keyboard.
- The DAI collection at electrickery.nl: software and documents.
