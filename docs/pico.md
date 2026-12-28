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
| Mixt Book Player Copera (Yamaha, Japan) | 00h | 60 |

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
- **The picture's line interrupt** comes at level 5, where the Mega Drive has it at level 4. One of the Copera's books (MAME's `mikeatmw`) and A Bug's Life
  have their code for a line's scroll there, and an empty routine or an endless loop at level 4.
- The books' memories and banks are the Mega Drive cartridges'.

## The Copera

Yamaha's Copera of 1993 is a Pico with more sound, MIDI and a microphone, and music books of its own. Pico books play in it too. No description of its registers
was found, so they were read from its cartridges' programs:

| Address | What |
|---|---|
| BFF801h | the YMZ263B's status |
| BFF803h, BFF807h | its first and its second channel's data |
| BFF805h | its register's number |
| BFF820h | the YMF262's status |
| BFF824h, BFF834h | its register's number, for either half |
| BFF828h | its data |
| BFF840h | the serial lines of two YM7128, an echo each: clock, data and word on bits 0 to 2 and on bits 4 to 6 |

- The [YMZ263B](../src/devices/sound/ymz263/README.md) plays and records samples, has the timers by which the music goes, and the MIDI port. It interrupts at level 2.
- The programs have an endless loop at level 3, so that the Pico's own voice can't interrupt here.
- **The FM sound** is a [YMF262](../src/devices/sound/ymopl/README.md) (OPL3). The programs' notes are the usual table for 49,716 samples a second.
- **The echo** ([YM7128](../src/devices/sound/ym7128/README.md)) is added to the direct sound: with the programs' own settings for "none" the chips are silent. Which chip
  belongs to which sound is a guess, from the settings: the one that programs leave on has the FM sound, the one with a choice of five halls the samples.
- **MIDI IN** has a small keyboard of seventeen keys from middle C: Q to P, with the black keys on the row of figures. MIDI OUT can be kept as a file.
- **The microphone** hears nothing.

## Open

- Interrupts of level 2 on Sega's consoles: some books have code for them, but what causes them isn't known.
- What writing "SEGA" at 800018h does.
- The lower half of the voice's control port, which holds an attenuation and a choice that isn't known: here every voice plays at full strength.
- "Keyboard Pico" of Korea stays black. MAME lists it as not working; its number, PICO-KBD, says that it needs a keyboard of its own.
- Whether the pen gives a place while it is off the board: here it always does.
- The waits for the RAM's refresh are the Mega Drive's; nobody has measured the Pico's.
- The three cartridges whose sets have pictures of the pages: showing them beside the television's.

- The Copera: which sound goes through which echo, the levels of its chips against each other, the microphone.

## Checked

- `tests/roms/pico`, a book of our own: the RAM, the version, the line interrupt, a message through the voice's queue, the keys, the pen and the pages.
- `tests/roms/pico/copera.asm`: the Copera's timers, MIDI, recording, samples, FM sound and echo. `[ymz263]`, `[ym7128]`: the chips.
- `[pico]`: books of the three regions start and turn their pages (local). `[sega315_5641]`: the voice.

## Sources

- notaz's "Pico doc" of 2008, made from the books' programs without the console: the pen's places, the registers.
- MAME @ db241df3f0, `src/mame/sega/segapico.cpp`, `src/devices/sound/315-5641.cpp` (BSD-3-Clause).
- 86Box @ be2200c23e, `src/sound/snd_ymz263b.c`, `snd_adlibgold.c`, `snd_ym7128.c` (GPL-2.0-or-later): the Copera's chips, as on the AdLib Gold.
- ares @ 620acad1fa, `ares/md/` (ISC): the 68000's waits, as in the Mega Drive.
