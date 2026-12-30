# Sol-20

Core id `sol20`: Processor Technology's Sol Terminal Computer of 1976, an 8080 with its keyboard and picture on one board
and S-100 cards for its memory.

## 1. Status

SOLOS, tapes both ways, programs and the printer were tried with real software (tests `[sol20]`).

- **Model.** One, with three personality modules (SOLOS, CONSOL, DPMON), two character generators, 8K to 60K.
- **Picture.** The VDM-1's 64 x 16 characters, scrolled by its register, at 60 or 50 Hz.
- **Keyboard** with its pad, UPPER CASE, SHIFT LOCK and LOCAL latching, REPEAT, and the restart keys.
- **Cassettes.** Two recorders at 1200 and 300 baud, loading (accelerated) and saving.
- **Sound.** The Music System's amplifier on the processor's INTE line.
- **Printer** on the parallel port; the serial port with nothing on its line.
- **Services.** Memory domains, registers, 8080 disassembler, tracer and hooks, on-screen keyboard, media slots.

Not there: the Helios II disk system (PTDOS), the Sol-10 (the same board without the S-100 slots), and other S-100 cards.

## 2. The hardware as emulated

- **Clocks.** A 14.318 MHz crystal gives the dots and, by a jumper, an 8080 at 1/7 (2.045 MHz), 1/6 or 1/5 of it. A line has
  102 character cells of nine dots and a frame 260 lines (59.99 Hz), or 312 (49.99 Hz) with the manual's own change.
- **Memory.** RAM from &0000; the personality module at &C000; 1K of system RAM at &C800; the display's 1K at &CC00; with
  60K, RAM from &D000 too. After a restart the module answers at every address until the processor fetches from &C000.
- **Waits.** None are made. Whether the display's memory takes any, or the processor's access shows in the picture, is open.
- **Ports.** &F8 and &F9 serial, &FA status and the recorders' motors, &FB cassette, &FC keyboard, &FD parallel, &FE the
  display's scroll register, &FF the sense switches.
- **Cassette.** The CUTS format: at 1200 baud a 0 is one half-wave of 600 Hz and a 1 a wave of 1200 Hz; at 300 baud the
  Kansas City standard. A UART puts the bytes together. Everything is read from the signal, however the tape was given.
- **Sound.** The machine has none of its own. Processor Technology's Music System is an amplifier on the INTE line, which
  the program switches with EI and DI.

## 3. Firmware

All local only: no permission to redistribute has been found. The ids and SHA-1s are in [firmware.md](firmware.md). SOLOS and
the 6574 character generator are required. The keyboard's own ROM (MM5740) isn't needed: the keys send what it would.

## 4. Media

| Slot | Files | |
|---|---|---|
| Tape, Tape 2 | `.svt`, `.wav`, `.csw` | Press Play, then `XE` in SOLOS loads and runs the next program; `GE` only loads it |
| Program | `.ent` | The bytes as SOLOS's `ENTER` takes them, put straight into memory and started |

SVT is the text form of a tape used by the Solace emulator and the Sol-20 archive. SOLOS's commands are capitals, so UPPER
CASE is down at power-on (a setting). `SA NAME 100 1FF` saves; the second recorder is `GE NAME/2`.

## 5. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `monitor` | sync | `solos` | The personality module |
| `ram` | sync | 48K | |
| `font` | sync | `6574` | Control characters as symbols, or (6575) as their names |
| `cpu_clock` | sync | 2.045 MHz | |
| `field_rate` | sync | 60 Hz | |
| `sense` | sync | 0 | The switches read at port &FF |
| `upper_case`, `accelerate` | sync | on | |
| `volume`, `tape_volume` | cosmetic | 50, 0 | |
| `cursor`, `blank_controls`, `reversed` | cosmetic | blinking, off, off | Switches on the display's board |

## 6. Checked against

MAME's driver and what SOLOS does. The tape decoder's method was tried in Python on 36 recordings of the archive's and read
them; the core's own hasn't run. Nothing was compared with a real Sol-20: REPEAT's rate (about fifteen a second) and the
Music System's filter are guesses.

## Open items

In the issue tracker, under [`core: sol20`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+sol20%22).
