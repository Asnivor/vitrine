<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# 24Cxx, the I2C EEPROMs

Vitrine's own, from Atmel's data sheets of the AT24C02 to AT24C16 and the AT24C256. The first user is the ColecoVision
cartridge board with a 24C02 or a 24C256 (`src/cores/shared/coleco_cartridge.h`).

- Sizes to 2K have one byte of address, with the upper bits in the device address; larger ones have two.
- A write goes round within its page: 8, 16 or 64 bytes. A read goes on through the whole chip.
- Left out: the time a write takes, during which the real chip doesn't answer; the write-protect and address pins.

The Philips PCD8572 of the BBC Master Compact has a folder of its own (`../pcd8572`), as a port of b2's.
