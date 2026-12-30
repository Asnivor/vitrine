<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
## Starting it

The machine starts at the prompt of CAT, its BIOS, with a card that has the maker's files on it. Type `help` for the list of commands. These are the ones you will use most:

- `dir` lists the card's files, `load FILE` puts one into memory at 0205, and `save 0200 02FF FILE` writes memory to a new file. Numbers are hexadecimal.
- `6502` and `z80` choose the processor, `slow` and `fast` choose 4 or 8 MHz.
- `run` starts the program at 0205. F12 stops it.
- `basicz80` starts BBC BASIC, where `CHAIN "NAME.BBC"` loads and runs a program from the card.

## Programs

Open a program and Vitrine puts it on a card and types what starts it:

- a `.bin` runs on the Z80 or the 65C02, whichever its code is for;
- a `.bbc` runs in BBC BASIC;
- a `.prg` runs in the 6502's BASIC. That one needs `basic65.bin`, which Vitrine can't include: copy it from the maker's card files into `userdata/firmware`.

A card image (`.img`) is used as it is, and starts at the prompt. You can save what you wrote to it as a new image from the Media screen.

## The models

Choose the CERBERUS 2100 unless a program asks for the 2080. The 2080 is the earlier board: it starts with the 6502 at 4 MHz, and the 2100 with the Z80 at 8 MHz.
