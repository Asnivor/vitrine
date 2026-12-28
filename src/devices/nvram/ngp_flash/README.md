<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Neo Geo Pocket's flash

A Neo Geo Pocket cartridge is one or two flash chips of 512K, 1M or 2M, in which a game keeps its scores beside itself.
They answer to the usual commands: identify, program a byte, erase a sector or all of it, and lock a sector for good.
They say that Toshiba made them (98h), and ABh, 2Ch or 2Fh for the three sizes.

It is a rewrite of ares @ 620acad1fa `ares/ngp/cartridge/flash.cpp` (ISC, Near). An identified chip takes new commands
at once, as in MAME.

## Open

- Programming and erasing take no time. An erased chip answers FFh once, whatever the address.
- Which addresses answer beyond the four of an identified chip isn't known. They give FFh.
- What is locked is in a state, but not in the cartridge's file.
