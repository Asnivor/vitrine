<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sega Pico (`pico`)

Sega's console for small children, sold in Japan from 1993 and in America and Europe from 1994. Its cartridges are books ("Storyware"): a child turns
the pages and touches the pictures with a pen, and the television shows what happens.

## The models

| Model | Version register | Pictures a second |
|---|---|---|
| Pico (America) | 40h | 60 |
| Pico (Europe) | 20h | 50 |
| Kids Computer Pico (Japan) | 00h | 60 |

The Korean consoles take American and Japanese books. A book that isn't for the model's region gets a message when it goes in.

## Using it

- **The pen** follows the mouse over the picture, or a gamepad's stick; the left button presses it. The place on the picture is the place on the board that
  the child draws on.
- **The book**: the right mouse button (Tab, or Y on a gamepad) moves the pen from the board to the open page and back. A cross on the picture shows where
  on the page it is; it can be turned off.
- **The pages** turn with Page Down and Page Up, or RB and LB. The console starts with the book shut, and most books wait for the first page.
- **The keys**: four coloured ones in a cross on the arrow keys, and the red one on Space.

The pages' pictures aren't in the cartridge images, so that one has to know, or try, what is where on a page.

## The machine

- The Mega Drive's 68000, 64K of RAM and 315-5313 with its tones ([megadrive.md](megadrive.md)), without the Z80 and the YM2612.
- **The registers** at 800000h: the version, the keys, the pen's place, a bit for each page that is turned, the voice.
- **The voice** is a [315-5641](../src/devices/sound/sega315_5641/README.md): a uPD7759 at twice the clock, with a queue of 64 bytes and an interrupt of
  level 3 while half of that or more is free.
- The books' memories and banks are the Mega Drive cartridges'.

## Open

- Interrupts of levels 2 and 5: some books have code for them, but what causes them isn't known.
- What writing "SEGA" at 800018h does.
- The lower half of the voice's control port, which holds an attenuation and a choice that isn't known: here every voice plays at full strength.
- "Keyboard Pico" of Korea stays black. MAME lists it as not working; its number, PICO-KBD, says that it needs a keyboard of its own.
- Whether the pen gives a place while it is off the board: here it always does.
- The waits for the RAM's refresh are the Mega Drive's; nobody has measured the Pico's.
- Yamaha's Copera, a Pico with FM sound and MIDI, is an entry of its own.
- The three cartridges whose sets have pictures of the pages: showing them beside the television's.

## Checked

- `tests/roms/pico`, a book of our own: the RAM, the version, a message through the voice's queue, the keys, the pen and the pages.
- `[pico]`: books of the three regions start and turn their pages (local). `[sega315_5641]`: the voice.

## Sources

- notaz's "Pico doc" of 2008, made from the books' programs without the console: the pen's places, the registers.
- MAME @ db241df3f0, `src/mame/sega/segapico.cpp`, `src/devices/sound/315-5641.cpp` (BSD-3-Clause).
- ares @ 620acad1fa, `ares/md/` (ISC): the 68000's waits, as in the Mega Drive.
