<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Super Cassette Vision (`scv`)

Epoch's console of July 1984, which Yeno sold in France, the successor of the Cassette Vision. Both models have the same ROMs; Yeno's
picture has 50 frames a second.

## The machine

NEC's uPD7801G at 4 MHz, with 4K of ROM and 128 bytes of RAM inside, Epoch's picture chip TV-1 and NEC's uPD1771C-017 at 6 MHz for the
sound.

| Address | What |
|---|---|
| 0000-0FFF | the processor's ROM |
| 2000-2FFF | 128 patterns of 16 by 16 dots |
| 3000-31FF | the characters, or blocks of colour, 32 by 16 |
| 3200-33FF | 128 sprites |
| 3400-3403 | mode, the blocks' colours, where the characters end, the characters' colours |
| 3600 | written: a byte for the sound chip |
| 8000-FF7F | the cartridge |
| FF80-FFFF | the processor's RAM |

**Ports.** Port A chooses the lines of the sticks and keys, port B reads them. Port C's bit 0 is the Pause button, bit 3 lets the sound chip
run, and bits 5 and 6 are the cartridge's bank.

**Interrupts.** INT2 comes when the picture is over (line 240) and INT1 when the sound chip wants another byte.

**The picture** shows 192 by 222 of its 256 by 256 dots. A sprite is one pattern, or up to four side by side, or a half or a quarter of one;
32 of each 64 may have a second pattern over them in another colour, which follows from the first. The core draws line by line. Lines 240 to
244 come after the interrupt and are drawn with line 240, as MAME draws the whole picture at one time and nobody has measured when the chip
reads its memory.

**Cartridges** have 8K to 128K, more than 32K in banks. Five known ones have RAM, 8K at E000 or 4K at F000 in place of the ROM. A dump
doesn't tell, so the core knows them by their SHA-1; the setting *RAM in the cartridge* is for others.

## Playing

The arrow keys, Z and X for the two buttons, or a gamepad. The console's own keys are 0 to 9, Backspace for CL and Return for EN, on a
gamepad Back and Start; P or the right shoulder button is Pause.

## Open

- The RAM in the cartridges is empty after each start; whether batteries kept it, and in which, wasn't looked into. Savestates have it.
- The dump of the characters was made from the screen.
- The sound chip's noise interrupts, which its ROM doesn't use as far as is known.
- The speed of Yeno's picture is MAME's guess.
- *Nebula* and *Soccer* were made twice; the second dumps weren't at hand.

## Checked

- `tests/roms/scv`: programs of our own for the processor, the sound chip and a cartridge, and our own characters.
- `[scv]`, `[upd1771]`, `[upd7801]`.
- All thirty cartridges at hand show their titles and start their games by the keys (local); *Kung Fu Road* and *Star Speeder* have a ROM of
  32K and one of 8K, which may come as one file of 40K.

## Sources

MAME's `src/mame/epoch/scv.cpp`, `src/devices/bus/scv/rom.cpp` and `src/devices/cpu/upd177x/` (BSD-3-Clause, Wilbert Pol).
