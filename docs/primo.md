# Primo

Core id `primo`: the Primo, a Hungarian home computer designed at SZTAKI in Budapest and made by Microkey from 1984.

## 1. Status

Built (2026-12-22):
- **Models.** The A-32, A-48 and A-64 with the touch plate, the B-32, B-48 and B-64 with moving keys, and the colour
  C-64.
- **Picture.** 256 x 192 dots in black and white, 256 x 256 on the C-64, 312 lines and 50.08 Hz, with the border a
  television shows (390 x 288).
- **Timing.** The CPU at 2.5 MHz, its waits on the RAM shared with the picture, and the frame interrupt.
- **Colour.** The C-64's adapter, written from its description: elements of four sizes and three palettes in turn.
- **Keyboard.** Both kinds, in their own rows, with the Hungarian letters.
- **Sound.** The speaker; the cassette output is a second volume.
- **Joysticks.** Two, on the B series' serial socket.
- **Tape.** `.ptp` and `.pri` files as BASIC's own signal, WAV and CSW; recording; the machine starts and stops the
  recorder. Loads are accelerated by default, with the memory the same as in real time.
- **Disk.** A Commodore 1541 on the B and C series' serial bus, from its own ROM; CDOS in ROM on the B-64.
- **Snapshots.** `.pss` and `.pp` files.
- **Services.** Memory domains, registers, Z80 disassembler, tracer and hooks, on-screen keyboard, tape and disk panels.

## 2. The machines

| `model` | RAM | Keyboard | ROM says |
|---|---|---|---|
| `a-32` | 16K | Touch plate | '84.1 |
| `a-48` | 32K | Touch plate | '84.1 |
| `a-64` | 48K | Touch plate | '84.1 |
| `b-32` | 16K | Keys | '84.2 |
| `b-48` | 32K | Keys | '84.2 |
| `b-64` | 48K | Keys | '84.2 |
| `c-64` | 48K | Keys | 85.2-C |

The number in a name counts the 16K of ROM. The A series has neither the serial bus nor the joystick socket.

## 3. The hardware as emulated

- **Clock.** One 15 MHz crystal. The CPU (a U880 or Z80) takes a sixth of it; a board can be set to a quarter (`fast`).
  A dot is two clocks, a line 480 dots.
- **Memory.** ROM at &0000. RAM from &4000. The last 16K of the RAM holds the picture in two pages, and is always at
  &C000 too.
- **Waits.** The picture and the CPU share that last 16K. While a line of the picture is drawn, an access to it waits for
  the picture's own fetch, once a byte. The borders and the rest of the memory have no waits.
- **Interrupt.** The start of the vertical blanking raises the NMI, if output bit 7 lets it. BASIC reads the keyboard
  there.
- **Ports.** &00 to &3F, written: the tape output (bits 0 and 1), the recorder's motor (2), the display page (3), the
  speaker (4), the joysticks' clock (6), the interrupt (7). Read: the key at the address asked for (0), the reset button
  (1), the tape (2), the blanking (5).
- **Reset.** The button is only an input: the ROM's interrupt routine sees it and restarts BASIC. `Power` is a real reset.
- **Serial bus (B and C).** Read at &40 to &7F and written at &80 to &BF. The hardware booklet of 1984 has both at &40;
  the ROMs of all the B and C machines and the B-64's CDOS disk write &80. The C-64 looks for a disk in units 8 to 11 when
  it is switched on, so the drive is given three seconds' start: without it the machine waits for ever for a drive that is
  still busy with its own.
- **Tape input.** The amplifier compares the signal with its own average, and silence reads high. This is needed for
  recordings that start from silence.
- **Recorder.** Its motor runs on for a tenth of a second when the relay opens, so the last bit of a recording is whole.
- **Joysticks.** A 74LS93 counts the clock's falling edges and a selector puts one contact after another on the line:
  left, down, right, up, fire. The counter starts again after a rest. `P1` is the stick games call JOY #1.
- **Colour adapter (C-64).** The picture's memory above the 192 or 256 lines carries a control row, the colours of the
  margin and of each element in up to three palettes, and how many frames each palette lasts.
  - A palette lasting 0 frames is shown for one. The description says the adapter's own program shows something else
    then, not what.
  - With no palette switched on, the last one stays.

## 4. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md). The disk drive uses the 1541 ROMs of the C64 core.

## 5. Controls

"Key ..." buttons carry the keyboard's legends. On the host: Return, CapsLock for UPPER, Ctrl for CTR, End for BRK and
Home for CLS. É is `;`, Á `'`, Ö `[`, Ü `]`, Ó the key left of 1, Ú Insert, Ő PageUp, Ű PageDown and Í Delete. `P1` and
`P2` with Left, Right, Up, Down and Fire are the joysticks. Then the tape's six buttons, `Reset` and `Power`.

The C-64 has the B series' rows here with the signs its ROM types, which are the A series' (`=` is Shift+0, `:` Shift+`.`).
No picture of its keys has been found, so their places are an assumption.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `b-64` | |
| `fast` | sync | off | The CPU at 3.75 MHz |
| `drive` | sync | `auto` | The 1541: when its ROM is found, always, or none |
| `cdos` | sync | off | The B-64's ROM with CDOS |
| `joysticks` | sync | on | The adapter, on the B and C |
| `remote` | sync | on | The machine starts and stops the tape |
| `accelerate` | sync | on | Shortens the loader's waiting loops |
| `volume`, `tape_volume` | cosmetic | 50, 0 | |
| `colour` | cosmetic | on | The C-64's adapter; off shows the machine's own picture |

## 7. Media

| Slot | Files |
|---|---|
| Tape | `.ptp`, `.pri`, `.wav`, `.csw` |
| Drive 8 | `.d64`, `.g64`; written back |
| Program | `.pss` snapshots and `.pp` programs, straight into memory |

From tape: press Play, type `LOAD` and Enter. Most programs start by themselves.

From disk: switch `cdos` on, put a CDOS disk in, hold BRK and press Reset. Then `CMD LOAD "NAME"`, `CMD SAVE "NAME"` and
`CMD $` for the catalogue.

## 8. Checked with

On the B-64 unless it says otherwise.

| Program | Result |
|---|---|
| Centipede | Plays from the second joystick in all directions, with fire and sound |
| Armageddon | Plays from the first joystick |
| Turbo Jack, Vili a bányász, Astro Blaster | Play, with sound; Vili on the A-64 (its text is scrambled on a B) |
| 338 recordings (`.ptp`, or `.pri` where there is no `.ptp`) | 336 load and start |
| `Angol.pri`, `Vegyes.pri` | Refused as not a `.pri` program. They are parts of a set; not looked into |
| Twelve of the recordings | Stop with a BASIC error. The ones looked at want the Graphics '85 extension or another part |
| 21 WAV recordings | 18 load and start |
| K.S. Copy, Turbo Jack and Vili (WAV) | Don't end: the files stop in the middle of their last bit |
| 52 snapshots and Cross Chase (`.pp`) | All run |
| CDOS boot disk (B-64) | Starts; a program is saved and loaded back |
| CDOS boot disk (A-64) | Not supported: it writes the serial bus of an add-on interface at &40 |

The recordings and snapshots were looked at as pictures after loading, and not all played.

Tests: `[primo]` (`src/cores/primo/tests/`), those marked "(local)" with the firmware: the files' formats and signal, the
colour adapter's rows, the joysticks' order, BASIC calculating on every model, the characters of the keys, the picture's
timing and waits, loads in both speeds, a program saved and loaded back on tape and disk, a game from tape and from a
snapshot, states and replay for every model.

## 9. Not done

- **The add-on disk interface** of the A series, and MAME's port &FD memory expansion: no description of either.
- **The printer** and the serial input.
- **Hammm.** Its player wasn't seen to move with the joystick; not explained.
- **What the colour adapter's own program shows** in the two cases of §3.

## 10. References

- *Primo füzetek*, the manufacturer's hardware booklet, with its schematic and corrections; the drawing of the "Primo
  '84.2" keyboard; the drawing of the adapter for two joysticks; the colour adapter's description; the CDOS booklet
  (primo.homeserver.hu).
- The ROMs' own code: the tape's signal, the serial bus's ports, the adapter's rows.
- MAME `src/mame/microkey/primo.cpp`, `primo.h`, `primo_m.cpp` and `src/lib/formats/primoptp.cpp` (BSD-3-Clause,
  Krzysztof Strzecha): the files' formats and the key matrix. No code was taken.
