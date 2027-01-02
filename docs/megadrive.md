<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sega Mega Drive and Genesis (`megadrive`)

Sega's console of 1988 with a 68000, a Z80 for the sound, a YM2612 and its own video chip.

## The models

| Model | Video chip | What sets it apart |
|---|---|---|
| Genesis (America), Mega Drive (Europe, Japan) | 315-5313 | YM2612 with its rough quiet notes |
| Genesis second model, Mega Drive II, Mega Drive 2 | 315-5660 | YM3438; the licence check |
| Mega Jet (Japan) | 315-5660 | a pad with six buttons built in; the television is outside |
| Nomad (America) | 315-5700 | a Genesis in the hand, with its own screen |
| Genesis 3 (America) | 315-6123 | the 68000's TAS writes to the RAM, which other models don't let it |
| Sega CD (America), Mega-CD (Europe, Japan) under a first console | 315-5313 | see [megacd.md](megacd.md); each needs its boot ROM |
| Their second models beside a second console | 315-5660 | the same with a later boot ROM |
| Wondermega and Wondermega M2 (Japan), X'Eye and CDX (America), Multi-Mega (Europe), Aiwa CSD-G1M (Japan) | either | both in one case |
| Pioneer LaserActive with Sega's module (America, Japan) | 315-5313 | both in the player; LaserDiscs, CDs and cartridges ([`megacd.md`](megacd.md)) |
| Genesis with 32X, Mega Drive with 32X, Mega Drive with Super 32X | 315-5660 | a second console with the 32X in its slot; needs its three boot ROMs |
| Genesis with Sega CD and 32X, Mega Drive with Mega-CD and 32X, with Super 32X | 315-5660 | the second Mega-CD and the 32X together, for the six games on disc that want both |

American and Japanese ones have 262 lines and a 68000 at 7.67 MHz, European ones 313 lines and 7.60 MHz. Many games look at the region and refuse
another console.

**The licence check** (TMSS) shows Sega's screen and keeps the picture off until the program has given its maker's name. Some early games
don't. It is a setting, off at first, and needs `tmss_usa.bin`.

## The machine

- Everything counts the crystal's clocks: the 68000 takes 7 for each of its own, the Z80 15. The 68000 is Moira, with its accesses at their own time.
- 000000-9FFFFF is the cartridge, A00000 the Z80's memory and sound, A10000 the controllers and switches, C00000 the video chip, E00000 to the
  end 64K of RAM. Reading where nothing answers gives what was on the bus.
- The Z80 has 8K of RAM and a window of 32K on the 68000's bus; each of its accesses there costs both processors some clocks. The 68000 loses
  clocks to the RAM's refresh.
- Copies by the video chip take the bus from the 68000.

## The picture on a television

The setting **Signal** shows the picture as the console makes it, or as a television does (`devices/video/tv_decoder`, "RGB machines"). The
colour carrier comes from the console's own crystal: fifteen dots last eight of its cycles with 320 dots on a line and three last two with
256; in PAL three last two, and six five. Columns of dots in turns at 320 are so near to the American carrier that they blend, with a slow
change of colour along the line: the waterfalls of *Sonic the Hedgehog*.

## Cartridges

Files are plain (`.md`, `.gen`, `.bin`, and `.32x` for the 32X), or a Super Magic Drive's (`.smd`), which are put in order. The header tells of RAM; a table by the image's
SHA-1 knows the boards that a header doesn't tell of:

- Sega's own bank switch (Super Street Fighter II) and RAM that shares its place with the ROM.
- The SVP of Virtua Racing: a Samsung SSP1601 with 128K of memory, `devices/cpu/ssp1601`.
- Serial memories of Sega, Electronic Arts, Acclaim, Codemasters; the J-Cart with two more controller ports; Triple Play and the second
  QuackShot.
- Sonic & Knuckles, whose slot on top takes another cartridge: it is a second media slot here.
- Unlicensed boards with protections, banks or RAM of their own.

What a battery or a serial memory kept is saved for each cartridge by itself. The CD unit's 8K and its cartridge's 128K have slots
for files of other emulators (`devices/storage/memory_card/mega_cd`).

## Controllers

Left on Automatic, a port has what the cartridge's header asks for.

- **Pads** with three buttons or six. On the keyboard A, B and C are Z, X and C, and X, Y and Z are A, S and D.
- **Sega's mouse**, by the host's.
- **Team Player** with four pads, or Electronic Arts' **4-Way Play**.
- **Light guns** (`cores/megadrive/light_gun`): Sega's Menacer, or Konami's two Justifiers, in the second port. The header of *Body
  Count* asks for one (letter G); the Menacer's own cartridge, *T2* and *Lethal Enforcers* are known by their titles. A gun sees the
  picture's own dots, line by line, as they are drawn. Its light lowers TH, which stops the video chip's counters and raises the
  68000's interrupt 2. The Menacer's receiver counts eight lines first. The lines are from Eke-Eke's and Ben Ryves's notes; the delay of
  each gun isn't measured, and was chosen so that a shot in the middle lands there. Away from the middle the three Menacer games are
  up to 13 dots off, because they take a line as 290 dots long. *Lethal Enforcers* is
  within 6 of its 256 dots (it finds the light by polling), but for the last 20 at the right, where the counter jumps and a shot
  falls short. The border setting moves the aim.

## The 32X

Two SH-2 at three times the 68000's clock (`devices/cpu/sh2`) with 256K, two frame buffers of 128K and sound by the width of pulses, all
between the console and the cartridge. `cores/megadrive/mega_32x`:

- It runs behind the console and catches up before each access of the 68000 and at the end of each line. An SH-2 runs by
  itself while it has all in its cache; before it uses the bus the other one gets as far, so that each sees what the other wrote at its
  time and waits for its turn. `TAS` keeps the bus from its read to its write, or two that meet by it would each find the lock taken.
- Their programs are translated into the host's instructions (`Sh7604Recompiler`, the setting "32X recompiler", on from the start), which
  changes nothing that the console does. *Virtua Fighter*, *Virtua Racing Deluxe* and *Chaotix* run 25 to 50% faster with it.
- They share one bus, whose accesses take as long as jgenesis measured on a console: 8 clocks a word from the cartridge, 5 from the picture, 10
  for up to 16 bytes from the memory. An SH-2 that reads the cartridge while the 68000 has it (the RV bit) stops until it is given back.
- The picture's mode, its buffer and each line's address are taken at the chip's own moment in the gap between two lines. The three modes: 256 colours
  by a palette, 32,768 colours, runs of one colour. Dots with bit 15 lie over the console's picture, the others show where the console has nothing.
- With 256 dots on the console the picture is made on 1280, as the 32X always has 320.
- An ordinary cartridge finds the console as if the 32X weren't there.
- The memory is refreshed every 356 clocks, for 7, as the boot program and the SH7604's manual have it.
- Together with the Mega-CD (`genesis_cd_32x` and its two sisters) the 32X finds no cartridge, and says so in the SH-2s' register. The first
  4M stay the CD's; 800000-9FFFFF are the 32X's, so a backup RAM cartridge has no place beside it. Its games load the SH-2s' program through the
  frame buffer. Two needed something that no cartridge had: *Corpse Killer* asks the DMA how far it is during a burst, and must wait for the
  answer; *Surgical Strike* has a jump in another jump's slot, and the exception must come back to where the first one leads.

## Notes

- The YM2612's voices are ymfm's, in time with the chip's own clock.

## Open items

In the issue tracker, under [`core: megadrive`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+megadrive%22).

## Checked

- `tests/roms/megadrive`, a cartridge of our own: the memories, each kind of copy, both interrupts, the counters, the Z80 and its window, the lines of
  the controllers for each step, then planes, window, sprites, shadow and light, and both sounds.
- `[megadrive]`: files and headers, banks and pads by themselves; cartridges of each board on the consoles (local). `[ssp1601]`: the signal processor.
- The 32X: a cartridge and boot ROMs of our own (`mega32x.asm`, `mega32x_boot.asm`), which time each memory, count the interrupts, send words
  through the queue and draw all three kinds of picture; `[mega32x]`: five games (local); `[sh2]`.

## Sources

- ares' `ares/md/` and `mia/medium/mega-drive.cpp` (ISC).
- jgenesis' `backend/s32x-core` and `cpu/sh2-emu` (GPL-3.0), for the 32X and the SH-2.
- MAME's `src/devices/bus/megadrive/`, `src/devices/bus/sms_ctrl/` and `hash/megadriv.xml` (BSD-3-Clause and CC0).
