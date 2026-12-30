# APF M-1000 and Imagination Machine

Core id `apf`: APF Electronics' M-1000, a games console of 1978, and the Imagination Machine of 1979, the computer it becomes
when it slides into a base with a keyboard, a cassette deck and BASIC.

## 1. Status

Working: cartridges, BASIC and tapes run; for the disks see section 8. What is here:
- **Models.** The console alone, and the Imagination Machine with 8K or 16K.
- **Picture.** The MC6847 in text, semigraphics and graphics, with its mode changed while the picture is drawn.
- **Sound.** The console's one bit speaker, and the tape's.
- **Controls.** Two hand controllers with a stick and twelve keys, and the teletype keyboard.
- **Cartridges.** Games, the one with RAM of its own, and BASIC, which the Imagination Machine puts in by itself.
- **Tape.** `.cas`, `.cpf`, `.apt`, WAV and CSW; recording.
- **Disks.** Two drives of 34 tracks, read and written.
- **Services.** Memory domains, registers, 6800 disassembler, tracer and hooks, on-screen keyboard, tape panel, disk
  information.

## 2. The machines

| `model` | RAM | |
|---|---|---|
| `m1000` | 1K, which is also the picture | Starts Rocket Patrol, the game in its ROM |
| `imagination` | 8K or 16K more | Shows its title until a key of a hand controller is pressed, then BASIC |

## 3. The hardware as emulated

- **Clock.** 14.318 MHz. The 6800 takes a sixteenth, 0.895 MHz, and has 57 cycles a line.
- **Memory.** RAM at &0000, repeated to &1FFF; the ROM at &4000 and again at &E000 for the vectors; cartridges at &6800 and
  &8000; the base's RAM at &A000.
- **Console's PIA (&2000).** The controllers' rows, the picture's mode, the speaker and the frame interrupt.
- **Keyboard's PIA (&6000).** The keyboard's rows and the tape.
- **Disk.** An FD1771 at &6500, on an inverted bus, and a latch at &6600 for the drive and the motors. The registers were read
  out of the BASIC ROM.
- **Power-on RAM.** The base's RAM comes on with a pattern: *Columns* misbehaves with zeroes everywhere.

## 4. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in [firmware.md](firmware.md).

## 5. Controls

`P1 ...` is the right hand controller and `P2 ...` the left. On the host, the arrows and the first pad are player 1's stick,
the numeric keypad its keys, with `Clear` on `.` and `Enter` on Enter.

The keyboard's buttons are `Key ...`. BASIC's statements are printed on the keys, and CTRL with a key types one. On the host,
ESC is Tab, RUB OUT Backspace, LINE FEED Insert, REPT PageDown, BREAK End and HERE IS Home. SHIFT with `-` is `=`, with `;` is
`+` and with `:` (the host's `'`) is `*`. Then the tape's six buttons, `Reset` and `Power`.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `imagination` | |
| `ram` | sync | `8k` | A tape loads only with as much RAM as the machine that saved it: nearly all have 8K, *Missile Impact* 16K |
| `rom` | sync | `standard` | `modified` has a monitor (`CALL 18450`), `trash` the game Trash II |
| `volume` | cosmetic | 50 | |

## 7. Media

| Slot | Files |
|---|---|
| Cartridge | `.bin`, `.rom` |
| Tape | `.cas`, `.cpf`, `.apt`, `.wav`, `.csw` |
| Disk drive 0, Disk drive 1 | `.dsk` (69,632 bytes: 34 tracks of eight 256-byte sectors), and images that say how their tracks are laid out |

- **Cartridge:** starts by itself.
- **BASIC:** press a key of a hand controller at the title.
- **Tape:** in BASIC, `CLOAD` and Return. At `REWIND TAPE, PRESS PLAY THEN RETURN KEY!` press Play and Return; when it has loaded, type
  `RUN`. The shelf does so.
- **Disk:** from BASIC, with its `INIT`, `SAVE`, `RUN` and `DIR`.

A tape holds the screen and all of the RAM, not a program by itself, so the media tool shows those two parts, with the sum
checked. It shows a disk's sectors, not yet its files.

## 8. Checked with

Cartridges: those of MAME's software list start (*Columns* in the Imagination Machine), among them *Backgammon*, *Baseball*,
*Blackjack*, *Bowling*, *Boxing*, *Brickdown*, *Casino*, *Catena*, *Hangman*, *Pinball*, *Space Destroyers* (its two ROMs as
one file) and *UFO*, and *Rocket Patrol* and *Trash II* from the console's own ROMs. BASIC and Extended BASIC answer.

Tapes: *Artist & Easel*, *Choplifter*, *Defender*, *Donkey Kong*, *Escape*, *Frogger*, *Pakman*, *Space Destroyers* and
*Super Frogger* load with the right sum and run, and *Missile Impact* with 16K. Five of the recordings are in stereo with
something else on the right track, which made them unreadable as an average of the two: Vitrine now reads the stronger track
alone.

`CSAVE` on a recording tape, `CLOAD` and `RUN` give the program back.

Disks: no disk image has turned up. `INIT` waited for ever, as it looks for the controller to be busy after a restore that
has nothing to do; that is changed, and the disk test covers it. `INIT` prepares a disk, `SAVE "NAME"` keeps the program and
`RUN "NAME"` only fetches it: a second `RUN` starts it. This BASIC has no `NEW`.

Speed: 18 to 25 times the machine's.

Tests: `[apf]` (`src/cores/apf/tests/`), those marked "(local)" with the firmware: Rocket Patrol, cartridges, BASIC, a
program kept on a disk, a tape, states and replay; `[apf_tape]`, `[apf_disk]` and `[m6800]`.

Our own test ROM, `tests/roms/apf/`, runs without anyone's firmware (`[testrom]`):
the RAM, text and both graphics modes, three tones, the interrupt loops, the keyboard and keypads.

## 9. Open items

In the issue tracker, under [`core: apf`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+apf%22).

## 10. References

- The BASIC and console ROMs: the disk's registers, the statements and the messages.
- MAME `src/mame/apf/apf.cpp` and `src/lib/formats/apf_apt.cpp` (BSD-3-Clause, Robbbert, Fabio Priuli): the wiring, the
  keyboard and the tape's layout.
