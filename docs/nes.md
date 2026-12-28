<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Family Computer and Nintendo Entertainment System (`nes`)

Nintendo's console of 1983, in the west from 1985.

## The models

| Model | Chips | What sets it apart |
|---|---|---|
| Family Computer (Japan) | 2A03, 2C02 | controllers on leads, a microphone in the second one, expansion port; its reset button leaves the picture chip alone |
| Family Computer with Disk System (Japan) | and the RP2C33 | the adapter of 1986 with 32K of RAM, 8K for the picture and another voice, and its drive |
| Sharp Twin Famicom (Japan) | the same | both in one case; its disk program shows another title |
| Nintendo Entertainment System (America) | 2A03, 2C02 | plugs for the controllers |
| Nintendo Entertainment System (Europe) | 2A07, 2C07 | 50 pictures a second, a slower processor, other pitches |
| Sharp Famicom Titler (Japan) | 2A03, 2C05 | a picture chip with RGB output |
| Dendy (Russia) | copies by UMC | 50 pictures a second with the blank so late that Japanese games keep nearly their speed |

## The machine

- The crystal's clock goes in twelfths (sixteenths in Europe, fifteenths in the Dendy) of a processor cycle. A dot of the picture has four or five. The
  picture is run to the moment of each access, so that a read or write falls between the right dots.
- **Processor**: `cpu/m6502`, the variant without decimal mode. **Sound**: `sound/rp2a03`. **Picture**: `video/ppu2c02`.
- **DMA**: the processor is halted at its next read and repeats that read until it is let go. Sprites take 513 or 514 cycles; a byte of a sample three or
  four, and the two interleave when they meet. A controller read twice in a row by this loses no bit.
- **Colours** are worked out from the composite signal's levels, with the emphasis bits; the RGB chip's come from its table. A setting swaps them.

## Cartridges

Files are `.nes`: iNES or NES 2.0. NES 2.0 also tells the memory sizes, the board's variant, the region and the controller; an old file gets the usual
ones. About 137 boards are known by their iNES number, among them all of Nintendo's, Konami's, Namco's, Sunsoft's, Irem's, Jaleco's, Taito's and Bandai's.
A file for another board is refused with its number.

- **Sound chips**: VRC6, VRC7, N163, MMC5, Sunsoft 5B. The Famicom plays them. The other consoles don't connect a cartridge's sound; there the
  setting "Volume of the cartridge's own sound" can turn it down.
- **Batteries and EEPROMs** are saved for each cartridge by itself.
- The buses' conflicts are there where the file says so (NES 2.0).
- MMC3's counter follows the picture chip's address line, with the wait that the real one needs. MMC5 counts lines by the names' reads.

## The Disk System

- Choose a model with it, and put a `.fds` file into the slot "Disk": it starts. Without a disk the console waits for one. It needs the ROM of its
  adapter (`docs/firmware.md`). A cartridge takes the adapter's place while it is in.
- A file holds all sides of a game. When the game asks for the other side, press Backspace ("Disk Side"): the disk comes out, is turned, and goes in. With
  four sides the next press gives the second disk.
- Loading takes as long as it did, up to seven seconds a side. The light shows that the drive runs.
- **What a game saves** goes onto the disk, and Vitrine keeps it as it does for other disks. The tab makes a disk read-only.
- A `.fds` file has only the blocks of a side. Vitrine puts the gaps, marks and check sums back that the drive's head sees.

## Playing

- **Pads**: a gamepad, or the arrow keys and those that the Controls page shows. The second gamepad is player 2.
- **Zapper**: the mouse points, its left button fires. It looks at the picture that is being drawn.
- **Arkanoid paddle**: the mouse's place across. **Power Pad**: twelve keys. **Four players**: Nintendo's adapter on the NES, the Famicom's own way there.
- **Cards with barcodes**: type a card's digits with the number keys, then press Insert to draw it through ("Barcode Swipe"). Insert again takes the
  same card. This works with the seven small cartridges for Bandai's Datach (all seven start; Dragon Ball Z makes a fighter of any barcode), each of which is
  a whole `.nes` file here, and with Epoch's Barcode
  Battler II for Barcode World ("Controllers" in the machine's settings, where the game isn't recognised).
- **Microphone**: M, for the few Famicom games that listen.

"Controllers" is chosen by the file if it is NES 2.0. For an old file choose the Zapper, the paddle or four players in the machine's settings.

## Open

- Family BASIC's keyboard, the Family Trainer mat and other things for the Famicom's expansion port.
- How fast a card goes through the Datach's reader isn't measured: other emulators' 1000 cycles for the narrowest bar.
- Boards of later pirated games and collections (the numbers 90, 163, 176, 178, 209, 211, 224 and others), `.unf` files, writing to UNROM 512's flash.
- The speech chips of Jaleco's and Bandai's baseball games, whose contents aren't dumped.
- The Disk System's plug at the back, and disks with a copy protection that lies in the gaps.
- The 2C02's decay of its sprite memory, and what the consoles' different 2A03 and 2C02 revisions do.
- Nintendo's Vs. System and PlayChoice are arcade machines and aren't taken.

## Checked

- `tests/roms/nes`, a cartridge of our own: both memories, the MMC3's banks and interrupts, sprites, every voice, every button. `nes_disk` stands in for the
  Disk System's ROM: it reads and writes a disk of our own, has it turned and plays the voice.
- `[ppu2c02]`, `[rp2a03]`, `[vrc6]`, `[vrc7]`, `[n163]`, `[x24c01]`, `[rp2c33]`: the chips by themselves.
- `[nes]`: files, boards by numbered banks, and a real cartridge for each family of boards (local).

## Sources

The drive's times and its shift register are from BizHawk's Disk System (MIT), its voice from MAME's `rp2c33_snd.cpp` (BSD-3-Clause).
nesdev.org's pages on the consoles, their chips and the boards; MAME's `src/devices/bus/nes/` (BSD-3-Clause) for what some boards' registers do, and its
`hash/nes.xml` (CC0) for which board a cartridge has.
