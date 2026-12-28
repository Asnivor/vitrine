<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Super Famicom and Super Nintendo (`snes`)

Nintendo's console of 1990: a 65C816, two picture chips, and a sound unit with a processor of its own.

## The models

| Model | What sets it apart |
|---|---|
| Super Nintendo (America) | 262 lines, 60.10 Hz; the region that American cartridges look for |
| Super Nintendo (Europe) | 312 lines, 50.01 Hz |
| Super Famicom (Japan) | the Japanese region |
| New-Style Super NES (America), Super Famicom Jr. | the smaller consoles of 1997 |

No firmware is needed. The sound unit's boot program is replaced by one of our own; with `spc700.rom` the real one is used.

## The machine

- Everything counts the crystal's 21.477 MHz (21.281 in Europe). The processor chip is [`devices/soc/s_cpu`](../src/devices/soc/s_cpu/README.md), the
  picture [`devices/video/snes_ppu`](../src/devices/video/snes_ppu/README.md), the sound
  [`devices/soc/snes_sound`](../src/devices/soc/snes_sound/README.md).
- 128K of RAM at 7E0000, its first 8K in the banks 00 to 3F and 80 to BF as well, and one byte at a time through the registers 2180h to 2183h.
- A frame ends as the picture does.

## Cartridges

`.sfc`, `.smc`, `.swc`, `.fig` and `.bin`, with or without a copier's 512 bytes. The header is looked for in the places of the four maps (LoROM, HiROM and
their large forms) and the likeliest one is taken. RAM with a battery is saved for each cartridge.

**The cartridges with chips of their own don't run yet**; the slot says which chip is missing. They come next: DSP-1 to 4, ST010, ST011, ST018, SuperFX,
SA-1, Cx4, OBC1, S-DD1, SPC7110, the clocks, the Satellaview's memory and the Sufami Turbo.

## Controllers

Each port takes a pad, the mouse or the Super Multitap (four more pads); the second one also takes the Super Scope and one or two Justifiers.
"Automatic" is a pad in each, and the mouse in the first one for Mario Paint.

## Open

- The cartridges' chips, as above.
- The sets of MAME's list whose program is in two or more ROMs: the parts have to be joined first.
- The first processor chip's fault (a DMA that ends as HDMA begins).
- The NTT keypad, the twin tap, the rumble pad; the MSU-1.

## Checked

- `tests/roms/snes`: a cartridge of our own: the memories, copies, product and quotient, a change of colour by HDMA, both interrupts, layers, objects, the
  turned layer, the sound unit with a program of its own, and every button of two pads.
- `[snes]`: headers, maps and controllers by themselves; cartridges in every model (local). `[s_cpu]`, `[snes_ppu]`, `[snes_sound]`, `[spc700]`, `[s_dsp]`:
  the chips.

## Sources

- ares (ISC), commit 620acad1fa.
- Fullsnes, for the registers.
