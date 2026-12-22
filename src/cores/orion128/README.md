# Orion-128

The Soviet home-built computer of 1990, its Z80 Card II and its successor, the Orion-Pro. What it does, how it was checked
and what is open is in [`docs/orion128.md`](../../../docs/orion128.md).

| File | Contents |
|---|---|
| `orion128.h/.cpp` | The machine: memory, ports, picture, sound, media, settings and the factory. One class, compiled for the 8080 and for the Z80 |
| `keyboard.h/.cpp` | The two keyboards: the Radio-86RK's and the MS 7007 |
| `tests/` | `[orion128]`; they need the firmware |

The memory maps, picture modes and the Orion-Pro's ports follow MAME's Orion driver (BSD-3-Clause); the colours, the Z80
card's pager and the ROM disk's pages follow Emu80 (GPL-3.0-or-later). Both were checked against what the ROMs and the
software do. No code was taken from either.
