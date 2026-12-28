<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MEGA65

The MEGA65 of 2022 (MEGA Museum of Electronic Games & Art): the Commodore 65 finished thirty years on, in an FPGA. The
core is `src/cores/mega65` (id `mega65`); its processor and video chip are in `src/devices`.

## Status

The Open ROMs start in PAL and NTSC and their BASIC answers; our test ROM's results all read GOOD (first build,
2026-12-26). Sprites and bitplanes show in the test ROM's pictures (second build). The Open ROMs' BASIC is
the C64's and knows neither the built-in drive nor the SD card.

With the machine's own ROM, 920413 (28 December 2026), BASIC 65 starts, takes its keys, shows the date and runs games from their
disks in the built-in drive.

## The machine that is modelled

The MEGA65 R3 board, in PAL or NTSC, as a program finds it once the hypervisor has started a ROM.

| Part | What it is | Where |
|---|---|---|
| Processor | 45GS02: the C65's 4510 with 28-bit addresses, Q and flat pointers, at 1, 2, 3.5 or 40.5 MHz | `cpu/m45gs02` |
| Video | VIC-IV | `video/vic4` |
| Sound | four SIDs, at $D400, $D420 (right), $D440 and $D460 (left) | `sound/sid` |
| DMA | the F018's lists and the MEGA65's "enhanced" ones, in the processor | `cores/mega65/machine.cpp` |
| Disk | the F011's registers, with one 3.5-inch drive of 800K | `storage/floppy/controllers/f011` |
| Memory | 384K of chip RAM (the ROM is its fourth and fifth 64K), 32K of colour RAM, 8 MB of attic RAM | |

| Model | Raster | Frame |
|---|---|---|
| `Mega65Pal` (default) | 1296 clocks of 40.5 MHz | 624 rasters, 50.08 Hz |
| `Mega65Ntsc` | 1287 clocks | 526 rasters, 59.83 Hz |

## Settings

| Setting | Values | What it does |
|---|---|---|
| `model` | `Mega65Pal`, `Mega65Ntsc` | The video standard. A program's write to $D06F's PALNTSC bit doesn't change it. |
| `rom` | `open` | The ROM that the hypervisor would load |
| `drive` | `none` (default), `1541`, `1581` | A drive on the serial bus, a real one with its own processor |
| `drive_unit` | `8` (default), `9`, `10` | Its number |
| `sound` | `stereo`, `mono` | Cosmetic: may change while it runs |

Presets: each model, and the PAL one with a 1581.

## Firmware

| Id | File | Licence | Ships? |
|---|---|---|---|
| `mega65.rom.open` | the Open ROMs' `bin/mega65_orfont.rom` (SHA-1 `0be99b0a...`), in `firmware/mega65/open-roms`. Also taken: `mega65.rom` with Retrofan's PXLfont (`bbdfca75...`) and the release of 23.08.2021 (`caee5a94...`) | LGPL-3.0-or-later, with some BASIC files MIT (Microsoft) | yes, the first: the PXLfont has no licence file, so the builds with it stay local |
| `mega65.1541ii`, `mega65.1581` | the C64's drive ROMs | Commodore's | no |
| `mega65.rom.920413` | the MEGA65's own ROM 920413 (SHA-1 `4214ba46...`). Anyone with the C65's ROM 910828 makes it with the public patch `920413.zip` of files.mega65.org (a BSDIFF40 file) | Cloanto's licence to owners of a MEGA65 | no: local only |

No Hyppo (the hypervisor's program, LGPL-3.0) is used: see Decisions.

## Hardware

**Time.** The unit is a part of the 40.5 MHz clock: seven to a clock in PAL, five in NTSC, so that a cycle of the
C64's speed is a whole number of them (288 and 198). The processor's cycle is one clock at full speed. At the other
speeds it is as long as gives the C64's, the C128's or the C65's number of cycles in a frame. FAST ($D031) alone is
3.5 MHz, with VFAST ($D054) 40.5 MHz; 65 written to $0000 forces 40.5 MHz. At 1 and 2 MHz the 6502's instructions have
the 6502's dead cycles. At full speed a read of data costs a second clock. The CIAs, SIDs, disk controller and serial
drives step once a C64 cycle. A DMA job runs inside the write that starts it, a clock for each byte read or written.

**Memory.** MAP first: a mapped 8K block is memory at its offset in its megabyte, whatever else is set. Then $D030's
ROM bits and the C64's port, each of which puts the ROM's first 64K ($20000) over an area for reading, writes going to
the RAM underneath. The I/O is at $D000 by the port alone.

| Address | Contents |
|---|---|
| $0000000-$005FFFF | chip RAM. The processor's port is at $0 and $1, the colour RAM's first 2K at $1F800 as well. |
| $0020000-$003FFFF | the ROM: read only until the hypervisor's call lifts that |
| $8000000-$87FFFFF | attic RAM |
| $FF7E000-$FF7EFFF | the characters that the VIC-IV shows for "the character ROM" |
| $FF80000-$FF87FFF | colour RAM |
| $FFD0000-$FFD3FFF | the I/O as each of the four personalities has it |
| $FFD6C00-$FFD6DFF | the disk controller's sector buffer |

**Input and output.** The key at $D02F chooses the personality: the C64's (VIC-II and SID repeated), the C65's ($A5,
$96) or the MEGA65's ($47, $53). The MEGA65's has the typing queue ($D610, in PETSCII at $D619, with $D60A), the modifiers ($D611), the matrix
by column ($D613, $D614), the hypervisor's traps ($D640-$D67F), the DMA controller ($D700-$D70E) and the arithmetic
unit ($D768-$D77F).

**The hypervisor.** reset() does what Hyppo does before it lets a ROM run: the ROM at $20000, write-protected, its C64
characters copied for the VIC-IV, the MEGA65's registers showing with the values of a started machine. Of its calls,
getversion, geterrorcode and the two that protect the ROM or not are answered; every other fails with "no such trap".

**The picture.** The VIC-IV draws 800 dots a raster, of which the 720 in the middle are given out, on 576 rasters
(PAL) or 480 (NTSC), for a 4:3 screen. A raster is drawn from the registers as they are when it ends. The monitor is
a VGA one.

**Keyboard.** The C65's with a MEGA key for Commodore's (the on-screen one has its own style, `mega65`), read through CIA 1 as the C64's with the ninth column, or by column at $D613, or as
characters from the queue at $D610.

## Media and what to type

| Slot | Files | How it starts |
|---|---|---|
| `disk`, the built-in drive | D81 | Open: the Open ROMs have no DOS for it |
| `serial` | D81 (1581); D64, G64 (1541) | Open. `LOAD"*",8` and `RUN` by hand |
| `program` | PRG, P00 | Put into memory at READY and run: from $0801 with the Open ROMs, from $2001 for BASIC 65 |

## Tests

| Tag | Where |
|---|---|
| `[m45gs02]` | the processor's own: Q, flat pointers, MAP's megabytes, the prefixes and interrupts, `INC $D019` |
| `[vic4]` | the chip's own: the reset state, the hot registers, the personalities, a character's dots, the raster interrupt, a palette entry |
| `[testrom]` | `tests/roms/mega65`: enhanced DMA lists, Q, a flat pointer, MAP with a megabyte, the arithmetic unit, a hypervisor call, the ROM's protection, loops a frame at 40 and 1 MHz, the last raster line, a key by matrix and by queue, four SIDs. PAL and NTSC. No digests yet. |
| `[mega65]` | `src/cores/mega65/tests`: the Open ROMs to READY in PAL and NTSC, a typed POKE, the keyboard's bindings, a state that replays. Local: skipped without the ROM. |

## Sources and their licences

| Source | Licence | Use |
|---|---|---|
| The MEGA65 Book (github.com/MEGA65/mega65-user-guide, the TeX) | GNU FDL 1.3 or later | Read: the processor, memory map, VIC-IV, DMA, hypervisor calls |
| mega65-core: `iomap.txt`, `docs/` | LGPL-3.0 (`LICENSE.txt`: "the VHDL source files ... are released under the GNU Lesser General Public License") | Read: the register list. Its VHDL may be ported with its notice; the table of PETSCII codes is (`matrix_to_ascii.vhdl`, commit 72c79621). |
| Xemu, `targets/mega65` and `xemu/cpu65.c` | GPL-2.0-or-later, each file's header | `vic4.c` and `vic4_palette.c` are ported in part (`devices/video/vic4`, with their notice). The others were read: which opcodes take a prefix, the speed table, what a started machine looks like. |
| Open ROMs (github.com/MEGA65/open-roms) | LGPL-3.0-or-later; some BASIC files MIT | Firmware, as a file |
| Hyppo and the SD card's programs (in Xemu's `memcontent.c`, and `sd_card_essentials_no_rom.zip`) | built from mega65-core's sources, LGPL-3.0 | Not used |
| The MEGA65's ROM, 920413 | closed: Cloanto's licence, for owners | Local firmware |
| Programs on files.mega65.org | their authors'; no licence stated for most | Test media, local only |

## Decisions

- **No Hyppo.** The hypervisor's work is done by the core and its calls are answered by the core. Running the real
  one needs an SD card with a FAT32 filing system holding the ROM and every disk image, and many checks of hardware
  that a player never sees. The cost: no freezer, no configuration program, no files read from the SD card through
  the hypervisor's DOS. To be looked at again if programs turn out to need those calls.
- **The built-in drive is a real drive**, the F011 reading a disk's flux, as the machine does with a disk in its own
  drive. The SD card's disk images, which the hypervisor serves through the same registers, aren't modelled.
- **A raster at a time.** The picture is drawn at the end of each raster from the registers as they are then, as
  Xemu does. A change in the middle of a raster shows from the raster's start.
- **PAL or NTSC is the model**, not $D06F: a movie's frame rate has to be known when it starts.
- **The SIDs' mix is ours**: each side its own two in full and the other side's at half. The real mixer's levels are
  the user's to set.
- **A SID that has never been written to isn't run**, to save its time.
- **Lag**: a frame in which neither CIA 1's ports nor $D610, $D613 or $D619 were read.
- **The clock** at $FFD7110 starts at the date of the setting `clock` and goes on by the frame. Writes to it are lost.
- **The serial drive's number** is 8 at first, for the Open ROMs. BASIC 65 has the built-in drive at 8: the preset with its
  ROM gives the serial drive 10.

## Open

- With ROM 920413 (28 December 2026) Mega Invaders, Snake 65, MegaQix, Ms. Pac-Man, Chopper 65, Dark Reaper, Peg Solitaire and
  Nobana's Wonderland start from their disks. *Elite 65* 1.1 stays on a black screen with a green border, *Unicone* draws its
  picture scrambled, and *Metris* stops at "LOADING METRIS".
- The VIC-IV: the raster rewrite buffer at double height, alpha blending, changes inside a raster. A sprite's Y is
  counted from the text's first raster (Y 50), not through Xemu's NTSC correction.
- The DMA controller's modulo, line drawing and "spiral" mode. The audio DMA's sine wave and cross volumes; its
  samples are fetched by the clock, not in the processor's idle cycles.
- The typing queue: no repeat of a held key; the ASCII characters of ALT and MEGA with a key.
- Setting the clock, the SD card, Ethernet, the 16-bit digital audio registers.
- The cycle counts at 40.5 MHz are the 4510's plus one for each read of data.
- The launcher card is the C65's, standing in: the one photograph of a MEGA65 on Commons has a doubtful claim of
  authorship (`ui/models/README.md`).
- `docs/media-library.md` is by format, and Commodore's rows there (D81, D64, G64, PRG, P00) are the MEGA65's too.
- The hypervisor's DOS calls, the freezer.
