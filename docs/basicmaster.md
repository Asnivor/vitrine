# Hitachi Basic Master Jr

Core id `basicmaster`: the MB-6885 of 1982, the last of the line that began in 1978 with the MB-6880, Japan's first home
computer.

## 1. Status

Runs (2026-12-24): it loads and plays its games from every kind of tape file. What was tried is in section 7.
- **Processor.** The HD46800 at 754,560 Hz, `devices/cpu/m6801` as the MC6800.
- **Picture.** 32x24 characters or 256x192 dots, both with the MP-1710 colour adapter's colours; 60 Hz.
- **Sound.** The five-bit converter, which the cassette's signal is heard through too.
- **Memory.** 16K, or 64K with some of it under the ROMs, and the switches between the two.
- **Cassette.** `.bin` and `.s` files as the machine's own signal at 300 baud, WAV, CSW, and recording.
- **Services.** Memory domains, registers, disassembler, tracer and hooks, on-screen keyboard, tape panel.

## 2. The machine

| `model` | Year | |
|---|---|---|
| `mb6885` | 1982 | Basic Master Jr, with the Level 2 BASIC |

The MB-6880 of 1978 and the Level 2 models after it aren't offered: their ROMs have not been preserved. TOSEC's programs
"for the Level 2" run on the Jr.

## 3. The hardware as emulated

- **Clock.** 48 cycles a line, 262 lines, 60 Hz: 754,560 Hz. A character of the picture takes one cycle.
- **Picture.** Characters at &0100, or dots from one of sixteen pages from &0900 that &EFE0 chooses. The colour adapter
  keeps a colour and a paper for each character, taken from its latch at &E890 as the character is written.
- **Timer.** An interrupt 60 times a second, as the picture ends.
- **Trace.** The non-maskable interrupt that &EF40 asks for comes one instruction of the program later. The monitor's G
  command steps over the first instruction with it to set its breakpoints, so nothing starts without it.
- **Cassette.** The converter's top bit is the signal; a comparator reads it back. The motor's relay is switched by
  reading or writing &EE20 (on) and &EE00 (off).

## 4. Firmware

All local only. The ids, sizes and SHA-1s are in [firmware.md](firmware.md). MAME marks the BASIC and the characters as
bad dumps; both do all that was tried here.

## 5. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `ram` | sync | `64` | 16K, or 64K with the memory expansion, which most programs need |
| `colour` | sync | on | The MP-1710 colour adapter |
| `accelerate` | sync | on | The monitor takes each byte off a playing tape at once |
| `volume` | cosmetic | 75 | |

## 6. Media

| Slot | Files |
|---|---|
| Tape | `.bin` (the bytes of a cassette), `.s` (S-records, played as the tape the monitor's P command makes), `.wav`, `.csw` |

- **BASIC**: `LOAD"NAME"`, RETURN and Play; when it is ready, `RUN`.
- **Machine code**: `MON`, RETURN; `L`, the name, RETURN and Play; then `G`, the address in four digits and
  SPACE (RETURN there gives the command up). The `.bin` files found start where they load; Inufuto's at 2200.

A `.bin` doesn't say where it starts, so the game shelf types the address of its first byte.

## 7. Checked with

A Python model with the same memory map, run on the real ROMs before the core was written: it starts, calculates, and
writes and reads its own tapes; the tones of its `SAVE` are the ones the tape files are played with. The core's tests do
the same and load Ascend (TOSEC, `.bin`), which plays in colour.

By hand with `vitrine-cli`: Ascend from its `.bin`, with its music, and Mazy from its `.s` and its WAV, which
start by themselves (Vitrine reads a recording to find what is on it). The sums in
TOSEC's `.s` files are wrong by one in every line, so they aren't looked at.

Test ROMs of our own (`tests/roms/basicmaster`) test the memory and what lies under the ROMs, the pages of dots, the
colour adapter, the timer, the trace interrupt, the converter and the keys without the firmware.

## 8. Not done

- **The printer**, and the other cards of the expansion connector.
- **The models before the Jr**: no ROMs.
- **The launcher's card**: no free photograph was found. The MB-6880, of which there is one, has another case.

## 9. References

- Enri's circuit diagrams and notes on the Basic Master Jr (cmpslv3.stars.ne.jp).
- MAME `src/mame/hitachi/bmjr.cpp` (BSD-3-Clause, Angelo Salese): facts. No code was taken.
