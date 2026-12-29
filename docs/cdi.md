<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Philips CD-i (`cdi`)

The players for "Compact Disc Interactive" that Philips sold from 1991 on. This core has those with the first of the boards, called "Mono-I".

## The models

| Model | ROM | What sets it apart |
|---|---|---|
| Philips CD-i 220 | `cdi220b.rom` | Europe: 312 lines, 50 pictures a second, 15 MHz |
| Philips/Magnavox CD-i 200 | `cdi200.rom` | America: 262 lines, 60 pictures, 15.1 MHz |

The player's ROM is needed: it has the CD-RTOS, an OS-9 for the 68000, and the menu. Later boards have other disc and sound chips and ROMs that go
with them: they are left out (see Open).

## The machine

- **Processor**: a [SCC68070](../src/devices/soc/scc68070/README.md) with its timers, UART and DMA. Time is in its cycles, 960 in a line.
- **Picture**: a [MCD212](../src/devices/video/mcd212/README.md) with two planes, each out of 512K that the processor works in too.
- **Disc and sound**: a [CDIC](../src/devices/storage/optical/cdic/README.md) with 15K of its own.
- **512K more** at 500000. The first players were sold without it; no program minds that it is there.
- **8K with a battery and a clock**: a [MK48T08](../src/devices/rtc/mk48t08/README.md). It keeps the games' scores and the player's settings, and is saved as
  "CDi-nvram". The clock starts at the time in the settings.
- **The 68HC05 "slave"** is done by what it does (`slave.cpp`), after MAME, not by running its program: the pointing device, the volume, what kind of disc is in.
- An address where nothing is ends in a bus error. Programs find out that way whether the MPEG cartridge is there.

## The pointing device

A cross or small stick with two buttons, which moves a pointer. A gamepad or the arrow keys move it the faster the longer they are held; a mouse moves
it as well. 60 times in a second the slave looks at it, and it tells the 68070 when something has changed. As the slave always looks, no frame counts as a
lag frame.

## Discs

`.chd`, `.cue` with its files, or `.iso`. A CD-i disc has sound and video sectors that an `.iso` of 2048 bytes a sector doesn't hold: only discs without
them work from one. Discs with sound tracks play in the player's own menu.

## Open

- The MPEG cartridge ("Digital Video"), and with it Video CDs and the films.
- The later boards ("Mono-II", "Mono-III", Roboco, the 910 and the 490) with their CIAP and MCD221.
- The front's display. The raw subcode with CD+G's pictures: images don't hold it.
- The lists of the MCD212 are read at one moment each.
