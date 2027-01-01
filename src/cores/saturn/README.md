<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Saturn

Sega's Saturn of 1994.

| File | What it is |
|---|---|
| `saturn.*` | the console: the two SH-2s, the memory map, the time between the chips |
| `sound_board.*` | the SCSP with its memory and the 68EC000 |
| `sound_aside.h` | the same on a thread of its own |
| `manager.*` | the SMPC: the console's switch-on, clock and pads |
| `controllers.*` | the pads and what else goes into the ports |
| `cartridge.h` | the cartridges: memory, ROM, saves |
| `follower.h` | a clock of fixed rate beside processors whose rate changes |
| `bus_times.h` | who has the bus of the two SH-2s, and when |

It is built from these parts of `src/devices/`: [`cpu/sh2`](../../devices/cpu/sh2), [`rtc`](../../devices/rtc),
[`soc/saturn_scu`](../../devices/soc/saturn_scu), [`sound/scsp`](../../devices/sound/scsp),
[`storage/optical/saturn_cd`](../../devices/storage/optical/saturn_cd),
[`video/saturn_vdp1`](../../devices/video/saturn_vdp1), [`video/saturn_vdp2`](../../devices/video/saturn_vdp2).

Parts follow Mednafen (beetle-saturn-libretro) (`863e8760cc`), Ymir (`d82da4045e`). The head of each file says what was
taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/saturn.md`](../../../docs/saturn.md). `tests/` holds
its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/saturn`](../../../tests/roms/saturn).
