<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# SD card

An SDHC card on an SPI bus, and a maker of cards out of loose files. The Commander X16 has the card behind VERA's SPI
port.

- **`sd_card.*`**: the card. `select()` is its chip select and `exchange()` a byte each way. Its blocks are a
  `DiskImage`'s (`storage/hard_disk/`), so an image of gigabytes stays in its file, and what is written is kept beside it.
- **`fat32_card.*`**: `make_fat32_card()` gives an image with one FAT32 partition and the given files in it, long names
  and folders included. It is at least 34 MB, since FAT32 has no fewer than 65,525 clusters.

**Where they come from:** the card is ported from the Commander X16 emulator's `src/sdcard.c` (2-clause BSD, Michael
Steil and Frank van den Hoef). `fat32_card.*` is Vitrine's own, from Microsoft's FAT32 specification.

**Changed from the original:**
- CMD8 repeats the voltage and check pattern it is sent, and CMD58's answer has its status byte.
- A written block is answered (05, then busy for a byte), as a real card does.
- What a card needs only for speed or erasing (CMD23, 25, 32, 33, 38) does nothing here either: they get a status byte.

**Tests** (`tests/sd_card_tests.cpp`): starting up, reading one block and several, writing, the end of the card, a state,
and a card made of files, read back as FAT32.
