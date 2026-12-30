<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sega Mega-CD and Sega CD (models of `megadrive`)

The CD drive for the [Mega Drive](megadrive.md), of 1991, and the consoles that have it built in. They are models of the Mega Drive's core, fourteen in
all, so that everything that goes for the console goes for them. Each needs its own boot ROM ([firmware.md](firmware.md)).

## The machine

- **A second 68000** at 12.5 MHz with 512K of its own, which the console sees 128K at a time while that processor stands.
- **256K of word RAM.** It goes from one processor to the other as a whole, or each has a half and they change places. A processor that reads it while it
  is the other's waits: the core takes the instruction back and tries it again.
- **The graphics processor** (`rotation.cpp`) draws a picture out of stamps along lines of any angle and scale, one access in three clocks.
- **The drive** (`cd_drive.cpp`) is done by what it does: ten nibbles of command and of state, 75 times in a second; the head takes up to a second and a
  half from edge to edge.
- **The decoder** is an [LC8951](../src/devices/storage/optical/lc8951/README.md) with 16K. Its data go to either processor, the program RAM, the word
  RAM or the sound chip.
- **Sound**: Ricoh's [RF5C164](../src/devices/sound/rf5c68/README.md) with 64K, and the disc through a fader of 1024 steps.
- **8K with a battery** keep the games' scores, and so does the cartridge with 128K, if the setting puts one in the slot.
  The console's own comes formatted, as its BIOS does it: with a new, empty one Sonic CD stops and sends the player to the BIOS's menu.

The second side runs behind the console and catches up whenever the console reads or writes something of it.

With a cartridge in the slot the console starts that, and the CD's part of the map moves up by 4M.

## The LaserActive

Pioneer's player of 1993 for LaserDiscs and CDs, with Sega's module (models `laseractive`, `laseractive_jp`), is a Mega Drive with a Mega-CD whose
second processor has 32 more registers to ask and 32 to set at FDFE41h: the trays and the motor, seeking by track, time and picture, a point to stop
at, playing by steps, fast and backwards, a picture held in memory, and the mixing of the sound. Its own ROM is the player's front panel. A Mega-CD's
game starts from there; the ROM then resets the gate array, and the drive listens to the ten nibbles as in any Mega-CD.

The player, the LaserDisc's image and the mixing of the pictures are [shared code](../src/devices/storage/optical/laserdisc/README.md), which NEC's
module, the same with a PC Engine, can use when there is one: LD-ROM² discs wait for that. `CdDrive` is the head for both.

- **An `.mmi` image** is read from its file as it plays, 30 GB for a side. "Disc Side" (Backspace) turns the disc or puts the next one in.
- **The picture** is then 1280 dots by both fields' lines, the disc's under the console's. Where the console's lies on the disc's was found by eye on a
  machine by ares's authors. Faders go by whether a dot is more than the backdrop.
- **Sound**: the disc's digital and analogue tracks, each with its own level and choice of sides.

What the registers do was measured on a LaserActive by ares's authors. The trays' and the motor's times weren't: a second here. The buttons on the
player and its remote control aren't there.

## What was measured

krikzz measured the console for a Mega-CD in an FPGA. Where its sources and ares differ, this follows them: the times of the decoder's interrupt, the
graphics processor's order of accesses, who waits for the word RAM, what registers read as.

A disc of another region isn't started by the console's ROM, so putting one in says which model it is for.

## Open items

In the issue tracker, under [`core: megadrive`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+megadrive%22).

## Checked

- `tests/roms/megadrive/megacd.asm`, a boot ROM of our own with a disc: the program RAM, the word RAM both ways, timers, interrupts, the sample and backup
  RAM, a picture turned by an eighth, and a sector copied two ways.
- `laser.asm` and `laserdisc.asm`, boot ROMs for the player, with a disc and with a LaserDisc of our own (`laserdisc.py`): a seek to a picture, a point to
  stop at, a step, and the code on the disc that stops it.
- Final Fight CD, Flink, Lunar, Silpheed and Sonic CD (all American) on the `segacd` model, into the first game screens.
- `[megacd]`: the graphics processor's priorities, the drive's commands; `[lc8951]`, `[rf5c68]`: the chips.

## Sources

- krikzz/mega-ed-pub @ 80708bec1c, `fpga/mapper/lib_mcd/` (MIT).
- ares @ 620acad1fa, `ares/md/mcd/`, `nall/nall/decode/mmi.hpp` (ISC), `thirdparty/qon/` (MIT).
- MAME @ db241df3f0, `src/mame/sega/mdconsole.cpp` (BSD-3-Clause): the boot ROMs' names and SHA-1s.
