# Rockwell AIM 65

Core id `aim65`: Rockwell's 6502 computer of 1977 with a full keyboard, a display of twenty characters and a printer, and Siemens' PC 100, the same board.

## 1. Status

- **The machine.** The 6502 at 1 MHz, the 8K monitor with its editor, five DL1416 displays, the thermal printer, the typewriter
  keyboard.
- **Languages.** BASIC, FORTH, PL/65, Instant Pascal and the assembler from their ROMs, or other ROMs in the sockets.
- **Programs.** Files straight into memory; cassettes through the monitor.

The picture is the board, drawn by `src/cores/boards`: its digits are as bright as the time the program lights them for, and
its keys can be clicked. The memory domain `Display` holds what each place shows, from the left.

## 2. The hardware as emulated

- **Display.** Each DL1416 keeps its four characters and draws them with sixteen segments and a cursor.
- **Printer.** Ten heating elements sweep over two characters each. The paper beside the display is what they burnt; it is also the
  machine's printer output.
- **STEP** makes an NMI after each instruction outside the monitor.

## 3. Controls

The keyboard is where a PC's is; F1 to F3 are on [ ] and ', PRINT is End, LF Down, DEL Backspace and ESC Tab.

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `ram` | sync | 4K | 1K, 4K, 16K, 32K |
| `rom` | sync | empty | BASIC, assembler, FORTH, PL/65, Instant Pascal |

## 5. Media

| Slot | Files | How it starts |
|---|---|---|
| Program | `.hex` `.ptp` `.txt` `.bin` `.prg` `.kim` | G and RETURN |
| ROM sockets | `.z26` `.z25` `.z24` `.z12` to `.z15` `.bin` `.rom` | 5 or 6, or N, by the socket |
| Tape | `.wav` `.csw` | L, IN=T, then Play |

Raw bytes go to 0200. BASIC: 5, then RETURN twice (memory size and width).

## 6. Firmware

All local only: no permission to redistribute them has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md).

## 7. Checked with

Tests `[aim65]`: the monitor of both models, keying in, the printer, BASIC (local), files, states and replay. Our own test ROM:
`tests/roms/aim65`.

## 8. Open items

In the issue tracker, under [`core: aim65`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+aim65%22).

## 9. References

- Rockwell's AIM 65 User's Guide and Hardware Manual. MAME `src/mame/rockwell/aim65.cpp` (GPL-2.0-or-later) was read; no code was taken.
