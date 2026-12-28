<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Ricoh 2C02 picture processing unit

`Ppu2c02<Bus>`: the picture chip of the Famicom and the NES, a dot at a time. `PpuKind` tells its kin apart: the 2C02 (262 lines), the 2C07 of the
European consoles and the copies in Asian and Russian ones (312 lines). The RGB versions 2C03 to 2C05 draw the same dots in other colours, which are the
machine's to choose: a dot here is a number of six bits and three of emphasis.

Written for Vitrine from the descriptions on nesdev.org; no emulator's code is in it.

- **Fetches** take two dots each, the address on the first, and every address goes to `Bus::ppu_address`: cartridges count lines by watching it.
- **Registers**: the address that is counted and the one that is written, as Loopy described them; a new address takes effect three dots after its
  second write. The latch that unread bits come from fades after some pictures.
- **Sprites**: the search for the next line's eight at dots 65 to 256 with its mistake after the eighth, the first one's hit, what the program reads
  of the sprite memory meanwhile.
- **The blank**: reading the status in the dot before it begins hides it. One dot fewer in every other picture, on the 2C02 only.

Not done: the decay of the sprite memory, the rows of it that are overwritten when drawing is switched off within a line, and which of its four phases to
the processor the chip starts in.

`tests/` has `[ppu2c02]`.
