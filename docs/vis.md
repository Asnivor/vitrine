<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Tandy Video Information System (`vis`)

Tandy's player of 1992 for the television, sold as the Memorex VIS (MD-2500) in Radio Shack's shops: a PC AT without keyboard and disks, with a CD-ROM
drive, an infra-red hand control and Microsoft's Modular Windows in 1M of ROM. About 70 discs came out.

## Using it

- Put a disc in and start it: the machine runs it by itself.
- The hand control has a cross, A and B, and 1 to 4. The arrow keys, Z or Enter, X, and 1 to 4 do the same.
- The "Save-It" memory card is always in, and what it holds is kept.

## The machine

Tandy's block diagram of the production machine (B000492, "Project 513", October 1992, on [tandyvis.com](https://tandyvis.com/dev)) says what is in it:

| Part | What | Here |
|---|---|---|
| Processor | 80286 at 12.5 MHz, 22 address lines | `cpu/i80286`; everything repeats every 4M |
| "Bob" | memory, DMA, timers and interrupts of an AT, PS/2 port | the usual chips, and registers at 26h and 27h that keep what is written |
| "Van Gogh" | VGA for NTSC, 28.6363 MHz, 256K | `video/ega_vga`, kind `kTandyVis` |
| ADAC1 | the palette, and colours without it | the same |
| "Yardbird" | samples, disc, memory card, hand control | `cores/vis/pcm.h` and the core |
| Sound | YMF262; mixer | `sound/ymopl` |
| Drive | Mitsumi, one-speed | `storage/optical/mitsumi_cd` |
| Memory card | Dallas DS6417, 32K | `storage/memory_card/ds6417` |

- **The mixer.** MAME calls the registers at 222h to 225h unknown. The ROM's sound driver shows them to be two chips of four channels, each with 64
  levels, a channel number and a switch, which fits the two Fujitsu MB87077 on the photograph of the developer's card. The driver fades the samples with
  the second chip's channels 0 and 1, and so do they here.
- **The ports at 23Ch** answer as Microsoft's InPort mouse does (DEh), and can raise its interrupt, as in MAME.

## Open

- Which mixer channels are the YMF262's and the disc's: both play at a fixed level.
- The 32K of RAM with a battery that the diagram has beside "Bob": where it is isn't known, and nothing was seen to look for it.
- The microphone and its converter; the PS/2 port's mouse and keyboard; a second hand control; the modem; the "video upgrade" slot.
- What "Bob"'s registers do. The ROM keeps its restart code in numbers 5 and 6.
- The waits of the video memory and the ports, the disc's seek times and the samples' exact clock aren't measured.
- A card of its own for each game, as there were more to buy.

## Checked

- `tests/roms/vis`, a ROM of our own: both parts of the RAM, the address line's gate, the disc by DMA, the card, the samples by DMA with their interrupt,
  a note, the hand control, and pictures in 8 and 16 bits and YUV.
- `[vis]`: the own screen and four discs (local). `[mitsumi_cd]`, `[ds6417]`: the parts.

## Sources

- MAME @ db241df3f0, `src/mame/trs/vis.cpp`, `src/devices/bus/isa/mcd.cpp`, `src/devices/machine/ds6417.cpp` (BSD-3-Clause, Carl).
- tandyvis.com: the block diagram, photographs of the developer's cards.
- The machine's own ROM, for the mixer and the chip set's registers.
