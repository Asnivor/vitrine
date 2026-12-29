<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Unisonic Champion 2711 (`champion2711`)

A console for card games of 1978, the only one made from General Instrument's Gimini 8950 set. Some five hundred were built, by MAME's
account. Its processor is the one that the Intellivision got a year later.

| Part | |
|---|---|
| Processor | CP1610, a cycle in 1.117 us, while it has the bus |
| Picture, sound, clocks | AY-3-8800-1 (GIC), `src/devices/video/ay38800` |
| 0000h-00FFh | RAM, a byte to a word; it is the picture |
| 0100h-07FFh | nothing; reads as 0 |
| 0800h-0FFFh | the console's program (9501-01009): Blackjack and Baccarat |
| 1000h-17FFh | cartridge |

Addresses are of words, and the upper three address lines aren't connected. "System Bus" in the debugger has two bytes for each word, the
upper one first, so a byte's address there is twice the word's.

## Time

A frame is 262 lines. The picture chip has the RAM for 194 of them, and the processor runs in the other 68, about 3,876 cycles. It gives the
bus back only after an instruction that may be interrupted, as BUSRQ works. In Vitrine a frame starts with the processor's turn, so what it
does with a button is in the same frame's picture.

## Controls

Each player has Yes, No and Reset. The processor asks for the first four with BEXT, which looks at any of four lines in one instruction.
Reset is a line of the console, the same from both controllers. On gamepads they are A, B and Start.

## Firmware

`champion2711.exec` is the console's ROM. `champion2711.charset` is the picture chip's character set, which has not been read from a chip:
the file is a drawing after the screen, and MAME marks it as a bad dump for that reason.

## Checked

- `[cp1610]`, `[ay38800]`, `[champion2711]`, and `tests/roms/champion2711`: our own program, characters and cartridge.
- The console's own games and the four cartridges start with the real ROMs.

## Open

- The colours are MAME's, which are the Intellivision's. No measurement is known.
- What a byte of 80h-BFh shows on the table isn't known. No program seen uses one.
- The first turn after switching on is shorter on the hardware (5,360 of the chip's clocks instead of 7,752).
