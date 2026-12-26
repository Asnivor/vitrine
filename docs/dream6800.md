<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# DREAM 6800

Core id `dream6800`: the computer that Michael Bauer described in Electronics Australia from May 1979, for readers to
build. A 6800, a 6821, 1K of RAM and 1K of ROM on one board, a hexadecimal keypad and a picture of 64 by 32 dots on a
television. Its ROM, CHIPOS, holds a monitor and a CHIP-8 interpreter.

## 1. Status

Written 2026-12-26. The tests are in `src/cores/dream6800/tests/`, our own ROM in `tests/roms/dream6800/`.

| Model | ROM |
|---|---|
| CHIPOS (the default) | the designer's 1K |
| Dreamsoft 2, Dreamsoft 2M | 2K, of later years; they ask for the address in words |

Tried and working:

- **CHIP-8 programs** (`.c8`, `.ch8`): Brix, UFO, Tetris and Blinky from MAME's `chip8_quik` list.
- **Machine code** (`.bin`): Dream Invaders.
- **The monitor**: bytes into the memory, a run, and a tape saved by one machine and loaded by another.
- **The speaker**, with its two pitches.

Open:

- A ROM with "Dreamsoft 1" is known only as a bad dump and is left out.
- No recording of an original tape was found: the cassette was tried only with tapes that the machine wrote itself.
- The sound was measured, not listened to.

## 2. Use

- A program goes straight into the memory at 0200h, as MAME's quick load does, and starts by itself. By hand: the
  address, then **FN** and **3**. For CHIP-8 that is `C000`, the interpreter; for machine code `0200`.
- Nothing shows of an address until its fourth digit is typed.
- **FN 0** changes the memory from that address on, two digits a byte. **FN** alone steps over a byte. Reset ends it.
- **Tapes** have no header and no check. Before FN 1 (load) or FN 2 (save) the first address goes to 0002h and 0003h,
  and the one after the last to 0004h and 0005h. After a reset the monitor wants an address before any FN, so type one.
- FN is Tab. The reset key is the machine's Reset.
- RAM: 1K as designed; the default here is 4K, which CHIP-8 programs expect. Many builders fitted that.

## 3. Hardware

| Address | What |
|---|---|
| 0000-03FF | RAM, to 17FF with more fitted. 0100-01FF is the picture: eight bytes a row |
| 8010-8013 | 6821 |
| C000-FFFF | the ROM, repeated |

The 6821: port A is the keypad, four rows on bits 4 to 7 and four columns on 0 to 3, read both ways round. CA1 says
that any key is down, CA2 is the FN key. Port B: bit 0 chooses the oscillator's pitch (2400 Hz for a one, else 1200),
which goes to the cassette and to the speaker; bit 6 turns the speaker on; bit 7 is the cassette's input, a one while
the tape's half waves are shorter than 300 us. CB1 gets a pulse every frame, and CB2 turns the picture on.

**Time.** The processor runs at 1 MHz. While the picture is on, it is halted for the 128 lines that show it, which leaves
it 59% of its time (MAME's figure; 312 lines of 64 cycles give exactly that). The frames' pulse is put at the end of the
picture here, so that a program has the rest of the frame: where it really is in the frame wasn't found written.

## 4. Sources

- [MAME's d6800.cpp](https://github.com/mamedev/mame/blob/master/src/mame/ausnz/d6800.cpp) (BSD-3-Clause, Robbbert),
  partly ported: see `THIRD-PARTY-NOTICES.md`.
- [Michael Bauer's DREAM 6800 archive](http://www.mjbauer.biz/DREAM6800.htm), with the articles and CHIPOS's listing.
  CHIPOS is said there to be in the public domain; the ROMs are local firmware all the same until that is checked.
