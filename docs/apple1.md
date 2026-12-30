# Apple 1

Core id `apple1`: the board that Steve Wozniak designed and Apple sold from 1976, about two hundred of them.

## 1. Status

Works (2026-12-30): of the 43 local tapes whose names have their addresses, all but one copy of *Star Trek* (section 10)
load by themselves and start. It runs at about 38 times real time.

- **Machine.** The 6502 at 1.023 MHz with the refresh's stolen cycles, 4K, 8K or 52K, the monitor, the terminal.
- **BASIC.** Already in memory at the start, or loaded from its cassette.
- **Cassette.** Apple's interface card: WAV and CSW, loading in real time or accelerated, and recording.
- **Programs.** `.snp` files and monitor text (`.txt`, `.mon`, `.hex`) and Intel HEX (`.hex`) go straight into memory.
- **Services.** Memory domains, registers, disassembler, tracer and hooks, on-screen keyboard, tape panel.

## 2. The hardware as emulated

- **Clock.** 14.31818 MHz: a dot is two clocks, a CPU cycle fourteen, a line 65 cycles, a frame 262 lines (60.05 Hz).
- **Refresh.** Four cycles of each line belong to the dynamic RAM, and the CPU's clock stands still in them. So the
  6502 runs at 0.96 MHz on average.
- **Memory.**

| Address | What is there |
|---|---|
| `0000` | RAM: 4K, or 48K with cards |
| `C000` to `C1FF` | The cassette interface |
| `D010` to `D013` | The 6820: keyboard at `D010` and `D011`, display at `D012` and `D013` |
| `E000` to `EFFF` | The second 4K of RAM, where BASIC goes |
| `FF00` | The monitor, 256 bytes in two PROMs of four bits each |

- **Terminal.** Shift registers hold 40 x 24 characters of six bits. It takes one character a frame, when the beam comes to
  the cursor: 60 a second. The only control code it knows is Return. The cursor is a blinking `@`.
- **Keyboard.** Seven data lines and a strobe. The PIA keeps one key, so one typed while the monitor answers is lost, as on
  the board.
- **Switching on.** The real one shows alternating `_` and `@` and does nothing until CLEAR SCREEN and RESET are pressed.
  The setting `autostart` does that for the user, and is on.
- **Cassette interface.** Any access to `C000` to `C0FF` turns the output over; from `C080` the input takes the place of
  the lowest address bit of the PROM that is read.
- **Sound.** None. The signal to the recorder can be heard with `tape_volume`.

## 3. Loading software by hand

| File | What to type |
|---|---|
| A tape (WAV, CSW) in machine code | `C100R`, Return, the addresses on its label (`2000.21FFR`), Return, **Play**; when the prompt `\` is back, the start (`2000R`) |
| A BASIC program's tape | `C100R`, `4A.00FFR300.FFFR`, **Play**; then `E2B3R` and `RUN` |
| BASIC's tape | `C100R`, `E000.EFFFR`, **Play**; then `E000R` |
| `.snp`, `.txt`, `.mon`, `.hex` | It is in memory once it is inserted: type its start and `R` |

Start the tape a second or two before the Return that ends the addresses: many recordings begin with a click or noise, which
the program takes for data if it already listens. Give all four digits of an end address below `0100` (`4A.00FFR`): the
program shifts the digits into the address before, so that `4A.FFR` is `004A` to `4AFF`.

The shelf and `run --game` do all this, from the addresses that TOSEC's file names have. Without them it is worked out from
the tape (`host::apple1_tape`): Apple's BASIC tapes begin with BASIC's own page, which has the end of its memory, and the
program lies right before that. Five machine code tapes are known by some of their bytes. Any other has to be loaded by hand.

## 4. Settings

| Setting | Values | Meaning |
|---|---|---|
| `ram` | 4, 8, **52** | 4K; 4K and 4K at `E000`; 48K and 4K at `E000` |
| `aci` | **on**, off | The cassette interface |
| `basic` | **on**, off | BASIC in memory from the start |
| `autostart` | **on**, off | CLEAR SCREEN and RESET pressed for the user |
| `accelerate` | **on**, off | The loader's waiting loop is cut short; the memory loaded is the same |
| `colour` | **white**, green, amber | The monitor's phosphor |
| `tape_volume` | **0** to 100 | The signal to the recorder |

The preset `apple1-1976` is the board as it was sold, with 8K, nothing in memory and its two buttons to press.

## 5. Controls

`Key ...` carry the keyboard's legends. On the host: End is RESET, Home CLEAR SCREEN, Backspace RUB OUT, Insert LINE FEED,
the left Alt ESC. `Reset` and `Power` are Vitrine's own.

## 6. Firmware

The ids, sizes and SHA-1s are in [firmware.md](firmware.md). All are local only: no permission to redistribute has been
found. `apple1.basic` is what BASIC's cassette leaves at `E000`; without it the setting `basic` does nothing.

## 7. References

- *Apple-1 Operation Manual* (1976): schematics and the monitor's listing.
- *Apple-1 Cassette Interface* (1976): schematic, the program's listing and its use.
- MAME `src/mame/apple/apple1.cpp` (R. Belmont, BSD-3-Clause): the PIA's wiring, the order of the 2513's characters and the
  `.snp` format, as behaviour.

## 8. Tests

`[apple1]`, in `src/cores/apple1/tests` and `src/devices/storage/program/apple1/tests`: the terminal, the keyboard's
codes, the monitor, 60 characters a second, the buttons, BASIC, programs in memory, tapes in real time against accelerated,
BASIC from its cassette against the file, eight programs from cassettes, a recording read back, and states.

Brutal Deluxe's recordings of Apple's own cassettes (AIFF) have no addresses in their names. Ten start by themselves:
BASIC, Blackjack, Football, Life, Lunar Lander, Mastermind, the Extended Monitor, TREK-II, Word Cross and Wumpus.
*Brian's Quiz* can't: its program runs to `1FFF`, and only `0400` to `0FFF` was saved on the tape.

Without anyone's firmware: `tests/roms/apple1`, our own ROM for the monitor's, the cassette interface's and the letters'
places. It tests the RAM, the terminal, the processor's speed against a frame, the interface's input at rest and every key.

By hand, with pictures (2026-12-24): every local tape with the script that the shelf types; CSW, `.snp`, `.txt`, `.mon` and
Intel HEX files; the recorder's signal; the same
input twice (`verify-determinism`).

## 9. Decisions

- **The keyboard** is Datanetics', the kind that Apple's manual names. Its shifted K, L, M, N, O and P give the signs of
  a teletype, because the monitor needs `_`.
- **52K** is the default, as most of today's programs need more than Apple sold.
- **Every key repeats nothing**: the encoders of the time had a separate REPEAT key at most.

## 10. Notes

- Two tapes of Computerland of Nashua's that TOSEC has under the Apple 1 ("Nightmare #6", one "Hamurabi") are Apple II tapes:
  they begin with a record of two bytes, a program's length, as Integer BASIC there writes it.
- The copy of *Star Trek* marked [p] has lost four bits after 30 seconds. The others are whole, and so is TREK-II, the later
  one for 12K.

## Open items

In the issue tracker, under [`core: apple1`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+apple1%22).
