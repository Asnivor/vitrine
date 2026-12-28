<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Xicor X24C01

`X24c01`: 128 bytes of EEPROM on two wires, in some of Bandai's Famicom cartridges (Dragon Ball Z, Magical Taruruuto-kun). It isn't one of the I2C chips
in `nvram/i2c_eeprom`: the byte after the start is the address with the direction, without a device's number. Written from Xicor's data sheet.

Left out: the five milliseconds that a write takes. `tests/` has `[x24c01]`.
