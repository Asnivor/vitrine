<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PCjr cartridges (.jrc)

A `.jrc` has a heading with the address; the ROMs alone are read as well. Both of the PCjr's slots share the addresses
from D0000h to EFFFFh, so where a cartridge goes is its own business and not the slot's. ROMs of 8 or 16 KB repeat
through the 32 KB that their select line covers.

Vitrine's own; it was in the `ibmpc` core.
