<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sony PocketStation

Core `pockstat`, in `src/cores/pockstat/`: the PlayStation's memory card of 1999 with a display and buttons, out of the console. One model. "ROM" chooses
between versions 061 and 110. The core is Vitrine's own, from Martin Korth's PSX specifications (problemkaputt.de).

## The machine

| Part | Where |
|---|---|
| ARM7TDMI: processor, with its fetches, waits and two interrupt lines | `devices/cpu/arm/arm7tdmi` |
| ROM of 16K | firmware `pockstat.bios` (061), `pockstat.bios_110` |
| 2K of RAM, three timers, clock and calendar, display of 32 by 32 dots, sound by a level of ten bits | `cores/pockstat` |
| The files that fill the 128K of flash memory | `devices/storage/memory_card/psx` |

A frame is a sixtieth of a second; the machine has no such thing. A tick is what all of the processor's speeds, 63 kHz to 8 MHz, have in common.

**The flash memory** is one medium: a card (`.gme`, `.mcr`, `.mcd`, `.mem`, `.vgs`, `.psm`, `.ddf`) or a file from one (`.mcs`, `.psx`, `.bin`), which goes to
an empty, formatted card. What is written stays with that file's name in the battery saves; without a file there is an empty card that keeps its files too.

**The buttons** show in the interrupts' register only while their interrupts are let through. The ROM's own handler gives up when it sees the fire button's
bit, so no program would start otherwise.

**A program's start.** ROM 061 says hello and wants the date whenever its battery was out, so at every power-on here; ROM 110 goes to the clock at
once. The script in `host/typing/loading.cpp` does both, then goes to the first file and starts it.

## What Rockman 2 to 5 read

These four read a byte from the flash memory, which answers only halfwords and words, and take what comes for an address in RAM that they write to. What comes
is left over from other accesses: the ROM code's last fetch, and some of the last word read from RAM (`undriven()` in the core). That much is in the
specifications and other programs look at it. When an interrupt came just before, the rule gives an address among the exceptions' jumps at the start of
the RAM, and the game destroys itself within a minute or two. It can't be so in a real unit. How it really is, we don't know. The core then takes the word that a ROM call
leaves, whose address is one that nobody uses, and all four play.

## Checked

- `tests/roms/pockstat` has a stand-in for the ROM and a program in a card's file.
- `[pockstat]` runs both ROMs and starts the local files: 103 cards and the four `.bin` programs that have a title. Their pictures were looked at one by one.
- `[arm7tdmi]` and `[psxcard]` are the processor's and the files' own tests.

## Open

- *Metal Gear Solid*'s program says "NO COPY": it is bound to the unit that it was downloaded to.
- *Poketro* stays at its title.
- Four homebrew files (*BreakThru*, *PacClone*, *Sample*, *Sporting Clays*) are bare code for a developer's loader, without a title; they aren't taken.
- The PlayStation as a partner: a unit in its memory card slot, and downloads from a game. Infrared has nobody at the other end.
- How loud the speaker is and how it sounds; ours is the bare level.
- The speed of the display's cells is a guess after the Visual Memory's.
