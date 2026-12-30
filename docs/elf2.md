# Netronics ELF II

Core id `elf2`: Netronics' ELF II of 1977, the kit made after Popular Electronics' COSMAC ELF.

## 1. Status

- **The machine.** 256 bytes of RAM, sixteen keys, two digits and the switches, as the kit came; or with the Giant Board,
  up to 60K and Netronics' typewriter keyboard.
- **Picture and sound.** The CDP1861's, black and white; Q through a loudspeaker. The two digits and Q's LED show under
  the picture.
- **Programs.** Machine code and CHIP-8 straight into memory; cassettes through the Giant Board, accelerated.
- **Services.** Memory domains with the system bus, registers, disassembler, tracer, execution hooks, the on-screen keyboard and the
tape panel.

## 2. The hardware as emulated

- **Clock.** Half of 3.579545 MHz; a frame of 262 lines of fourteen machine cycles, 61 Hz.
- **Keying in.** RUN down holds the CPU in reset. With LOAD up too, IN stores the byte keyed in at the next address by
  DMA; with M/P up it only shows it.
- **Keys.** The pad gives the last two digits pressed on INP 4, IN is EF4, and EF3 is a key being down.
- **Giant Board.** A monitor of 256 bytes at F000 and the cassette interface on Q and EF2.
- **ASCII keyboard.** INP 7 and EF3, in place of the pad's flag.

## 3. Controls

The pad is on 1 2 3 4, Q W E R, A S D F and Z X C V in the places the pad's keys have. RUN is Home, LOAD End, M/P Page
Down and IN Keypad Enter or Insert.

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `ram` | sync | 16K | 256 bytes, 4K, 16K, 60K |
| `giant_board` | sync | on | |
| `ascii_keyboard` | sync | off | For Tiny BASIC |
| `accelerate` | sync | on | Shortens the loader's waiting loops; the memory loaded is the same |
| `volume`, `tape_volume` | cosmetic | 50, 0 | |

## 5. Media

| Slot | Files | How it starts |
|---|---|---|
| Program | `.hex`, `.bin`, `.ram`, `.cos`, `.ch8`, `.c8` | By itself, with RUN up |
| Tape | `.wav`, `.csw` | From the Giant Board's monitor |

## 6. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md).

Without the Giant Board none is needed. The ROM set of the machine in MAME (`elf2`) was not found; the monitor here is the
Intel HEX file of the same program.

## 7. Checked with

Tests `[elf2]`: a program keyed in with the switches, the display and the IN key's flag (these two need no files); the
monitor's commands, a tape saved and loaded, games, CHIP-8 programs, Tiny BASIC, states and replay.

## 8. Open items

In the issue tracker, under [`core: elf2`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+elf2%22).

## 9. References

- Netronics' ELF II manuals; Popular Electronics, August 1976 to 1977; the CDP1802 and CDP1861 datasheets.
- MAME `src/mame/netronics/elf.cpp` (BSD-3-Clause, Curt Coder). No code was taken.
