# Netronics ELF II

Core id `elf2`: Netronics' ELF II of 1977, the kit made after Popular Electronics' COSMAC ELF.

## 1. Status

- **The machine.** 256 bytes of RAM, sixteen keys, two digits and the switches, as the kit came; or with the Giant Board,
  up to 60K and Netronics' typewriter keyboard.
- **Picture and sound.** The CDP1861's, black and white; Q through a loudspeaker. The two digits and Q's LED show under
  the picture.
- **Programs.** Machine code and CHIP-8 straight into memory; cassettes through the Giant Board, accelerated.
- **Full BASIC.** Netronics' BASIC in ROM with its calculator chip, on a terminal at 300 baud.
- **Services.** Memory domains with the system bus, registers, disassembler, tracer, execution hooks, the on-screen keyboard and the
tape panel.

## 2. The hardware as emulated

- **Clock.** Half of 3.579545 MHz; a frame of 262 lines of fourteen machine cycles, 61 Hz.
- **Keying in.** RUN down holds the CPU in reset. With LOAD up too, IN stores the byte keyed in at the next address by
  DMA; with M/P up it only shows it.
- **Keys.** The pad gives the last two digits pressed on INP 4, IN is EF4, and EF3 is a key being down.
- **Giant Board.** A monitor of 256 bytes at F000 and the cassette interface on Q and EF2.
- **ASCII keyboard.** INP 7 and EF3, in place of the pad's flag.

- **Full BASIC and Math board.** 6K of ROM from address 0, with memory from 2000 up, and National's MM57109
  (`src/devices/cpu/mm57109/`): OUT 5 gives it an instruction or a digit, with its reset line in bit 6; INP 2 reads a digit
  of the result, the error flag in bit 5 and ready in bit 6; EF2 says that a digit or an error is there. The terminal is on
  the Giant Board's serial lines, Q and EF4, both upside down.

### Full BASIC

Choose the preset *Netronics ELF II with Full BASIC*. After a power-on Vitrine does what the manual asks for: it keys in
the start of BASIC at address 0003 in the Giant Board's monitor, and presses RETURN on the terminal, by which BASIC
measures the line's speed. Then answer `WIDTH(32-64)?` with 32 or 64.

- After RESET, key in `00`, `00`, `05`, each with IN, for a warm start that keeps the program.
- Sums are written the way the chip works, with the numbers first, and begin with `#`, which is also ENTER:
  `PRINT #2#3*` is 2 times 3, and `A=#B#7/` divides B by 7. `PRINT` itself takes only variables, strings and such sums.
- The chip's functions: `SQRT`, `SQRE` (the square), `IX` (1/x), `YX` (y to the power x), `EX`, `TENX`, `LNX`, `LOG`,
  `SIN`, `COS`, `TAN`, `INV` (before one of those three), `RAD`, `DEG`, `PI`, `EE` (exponent), `CS` (change sign), `XY`,
  `ROLL`, `POP`, `MS`, `MR`, `XM`, `TOG` (scientific notation), `CL`.
- A program has to finish with `END`, or BASIC starts afresh.
- `SAVE` and `LOAD` use the cassette recorder: start it first. The terminal shows rubbish while they run, since the
  tape's signal is on its line too, and `SAVE` ends without a prompt.
- An error is `CONDITION #` with the place in the ROM that found it: 2889 is the calculator chip's error flag.

The terminal is a plain one of 80 by 24 characters. Its user waits for each character's echo, because BASIC misses what
arrives while it sends.

## 3. Controls

The pad is on 1 2 3 4, Q W E R, A S D F and Z X C V in the places the pad's keys have. RUN is Home, LOAD End, M/P Page
Down and IN Keypad Enter or Insert.

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `ram` | sync | 16K | 256 bytes, 4K, 16K, 60K |
| `giant_board` | sync | on | |
| `ascii_keyboard` | sync | off | For Tiny BASIC |
| `full_basic` | sync | off | Full BASIC and Math board, with its terminal in place of the CDP1861's picture. Brings the Giant Board |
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
monitor's commands, a tape saved and loaded, games, CHIP-8 programs, Tiny BASIC, states and replay. Full BASIC: sums, the chip's error, and a program saved to a tape, loaded and run.
Our own ROMs (`tests/roms/elf2/`) stand in for the monitor and for Full BASIC.

## 8. Open items

In the issue tracker, under [`core: elf2`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+elf2%22).

## 9. References

- Full BASIC: Herb Johnson's account of the board with the ROM's disassembly
  (<https://www.retrotechnology.com/restore/elfII_math.html>); T. Setaro, "Full Basic Number Cruncher sans BASIC", Ipso
  Facto 28, March 1982; National's MM57109 data sheet.
- Netronics' ELF II manuals; Popular Electronics, August 1976 to 1977; the CDP1802 and CDP1861 datasheets.
- MAME `src/mame/netronics/elf.cpp` (BSD-3-Clause, Curt Coder). No code was taken.
