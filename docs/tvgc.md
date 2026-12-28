<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Elektor TV Games Computer (`tvgc`)

A kit that the magazine Elektor published in 1979: an Interton VC 4000's processor and picture chip with 2K of RAM, 28 keys, two sticks, a
cassette interface and a monitor in ROM. The extension board of 1981 adds 3K of RAM and two AY-3-8910s. Magazine, records and Paul Holmes'
book *The TV Games Computer* (1981) had some fifty programs. The book has the circuits and the monitor's listing, and this is from it.

| Model | |
|---|---|
| `extended` | with the extension board |
| `basic` | the first board |

## Map

| Address | What |
|---|---|
| 0000-07FF | the monitor |
| 0800-0FFF | RAM; the monitor's own up to 08BF |
| 1000-1BFF | the extension's RAM, but for 199C-199F and 19BC-19BF, which are inputs |
| 19BF, 1DBF | read: the tape in bit 7. The first monitor reads 19BF by mistake, which the extension's switches S3 and S5 allow for |
| 1D00-1D0F, 1D10-1D1F | the sound generators' registers, written only |
| 1DFF | written: the tape, by bit 7 |
| 1E88-1E8E | the keys, a column each, as the VC 4000's keypads |
| 1F00-1FFF | the 2636 |

The first board leaves address lines out: the keys and the 2636 come again at 1680 and 1700, and the tape at 1980. Clocks, picture and sticks
are the VC 4000's ([vc4000.md](vc4000.md)); the generators have 1.773 MHz. The four low bits of the first one's port A set how loud the 2636's
tone is, once that port is an output.

## The keys

    n/a    RCAS   WCAS   C  D  E  F
    START  BP1/2  REG    8  9  A  B
    n/a    PC     MEM    4  5  6  7
    RESET  -      +      0  1  2  3

After a reset the monitor waits for START and shows IIII. MEM, an address and + show memory, where two digits write a byte. PC shows where to
begin, and + begins. RCAS, a file number from 1 to F and + read a tape; WCAS asks for first address, last address, start and number. Games
take the left half's keys for one player and the right's for the other.

## Files

- **Tapes** (WAV or CSW), read and written by the monitor.
- **Programs** straight into memory: `.tvc` (a 2, the address, the start, the bytes) and `.pgm` (all of memory from 0). What such a file has for the
  2636 goes in when the monitor lets the program go, because its own start wipes the chip. Vitrine then presses START, PC and +.

## Open

- Mono, as the book prefers; the generators could be left and right.
- The volume of the tone against the generators, and the steps of its volume, are guesses: equal steps.
- Games' cartridges on the extension board's connector.
- The effects board at 1E80 that the book mentions was never published as part of it.

## Checked

- `[tvgc]`; `tests/roms/tvgc`, our own monitor with a program.
