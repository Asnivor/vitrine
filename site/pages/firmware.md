<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Firmware

Most of these machines had a ROM chip with BASIC or an operating system in it, and the emulated machine needs a copy of it to start.

Vitrine includes the ones it is allowed to. You can use these machines straight away:

- with their original ROMs: the ZX Spectrum, Amstrad CPC and SAM Coupé, whose owners or authors gave permission, and the Agon, Aquarius+, CERBERUS and Neo6502, whose firmware is free software;
- with free replacements, written by other people: the Atari 8-bit machines and 5200 (AltirraOS), Atari ST, TT and Falcon (EmuTOS), C64 and MEGA65 (Open ROMs), MSX (C-BIOS), Game Boy Advance (Cult of GBA's BIOS) and Casio Loopy (Gloopy's ROMs).

A replacement runs a lot of software, but not everything. If you have the original, add it. The page for each machine says which of its files come with Vitrine, and whether each is the original or a replacement.

The other ROMs are still under copyright, and you will have to find your own copies. We can't supply them or tell you where to get them. Each machine's page also lists the files it needs, with their sizes and checksums, so you can check that yours are good.

## Adding files

Drop them onto the start screen. You can also copy them into the `userdata/firmware` folder, which the **Open firmware folder** button opens for you. It doesn't matter what the files are called, because Vitrine identifies them by their contents.

## Checking what you have

Select a machine on the start screen and press **Firmware** to see which files it wants and which ones Vitrine has found. The machine won't start without the required ones. The optional ones are for particular models or add-ons.
