<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Mega Drive

Sega's Mega Drive of 1988, called the Genesis in America, with the Mega-CD, the 32X, the LaserActive and the other
consoles built from it.

| File | What it is |
|---|---|
| `megadrive.*` | the console: who has which bus, the memory maps, the waits |
| `cartridge.*` | the boards in the cartridges: ROM banks, saves, protection |
| `svp.*` | the cartridge with the SVP, a processor of its own |
| `controllers.*` | the pads, the mouse, the multitaps |
| `light_gun.*` | the Menacer and the Justifiers |
| `mega_cd.*` | the Mega-CD: its 68000, its memory and registers, the sound chip |
| `cd_drive.*` | the Mega-CD's drive |
| `rotation.*` | the Mega-CD's chip that turns and scales pictures |
| `mega_32x.*` | the 32X: two SH-2s, the picture and the pulse-width sound |
| `screen.h` | the video chip's rows as one picture, with or without the border |

It is built from these parts of `src/devices/`: [`cpu/sh2`](../../devices/cpu/sh2),
[`cpu/ssp1601`](../../devices/cpu/ssp1601), [`cpu/z80`](../../devices/cpu/z80),
[`nvram/i2c_eeprom`](../../devices/nvram/i2c_eeprom), [`nvram/x24c01`](../../devices/nvram/x24c01),
[`sound/rf5c68`](../../devices/sound/rf5c68), [`sound/sn76489`](../../devices/sound/sn76489),
[`sound/synth`](../../devices/sound/synth), [`sound/ym2612`](../../devices/sound/ym2612),
[`storage/optical/cd_image`](../../devices/storage/optical/cd_image),
[`storage/optical/laserdisc`](../../devices/storage/optical/laserdisc),
[`storage/optical/lc8951`](../../devices/storage/optical/lc8951),
[`video/sega315_5313`](../../devices/video/sega315_5313).

Parts follow ares (`620acad1fa`), jgenesis (`0c8b052428`), krikzz/mega-ed-pub (`80708bec1c`), MAME (`db241df3f0`). The
head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/megadrive.md`](../../../docs/megadrive.md). `tests/`
holds its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/megadrive`](../../../tests/roms/megadrive).
