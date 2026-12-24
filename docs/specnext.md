# ZX Spectrum Next

Core id `specnext`: the Spectrum that SpecNext Ltd made in 2020 from the design of Victor Trucco and Fabio Belavenuto, with
an FPGA in the place of its chips.

## 1. Status

First stage (2026-12-24): written, **not yet built or tried with real programs**. `.nex` programs go straight into the
memory. The SD card, divMMC and NextZXOS are the next stage; what else is missing is in section 7.

## 2. The machine

One model, `next`: the Next of the first Kickstarter campaigns with all of its 2 MB.

| Setting | Kind | Default | |
|---|---|---|---|
| `refresh` | sync | 50 | 50 or 60 Hz at power-on (register &05 bit 2) |
| `joystick_1`, `joystick_2` | sync | Kempston 1, Sinclair 2 | What each socket is until a program sets it (register &05) |
| `volume`, `beeper_volume`, `dac_volume` | setting | 45, 40, 60 | |

## 3. The hardware as emulated

- **CPU.** The Z80N, the Z80 with further instructions of its own, at 3.5, 7, 14 or 28 MHz. At 28 MHz each read of memory takes a
  cycle more.
- **Memory.** Eight slots of 8K, each with any of 224 pages (registers &50 to &57). The ports of the 128, the +3, the
  Pentagon 1024 and the Profi page too. Layer 2 can be laid over the lowest 16K or 48K.
- **Timing.** That of a 48K, a 128K, a +3 (the default) or a Pentagon, at 50 or 60 Hz.
- **ULA.** Timex's second screen, its colours by line and 512 pixels; ULA+; ULANext; LoRes; scrolling and a window.
- **Layer 2.** 256x192 and 320x256 in 256 colours, 640x256 in 16.
- **Tilemap.** 40 or 80 columns by 32 rows, of 256 or 512 tiles.
- **Sprites.** 128 of 16x16 in 256 or 16 colours, up to eight times as large, turned, mirrored, and in groups.
- **Mixing.** The six orders and the two that add colours, the stencil, and Layer 2's colours that go in front.
- **Copper.** 1024 instructions. Its writes fall where the beam is, within a line too.
- **DMA.** Port &6B as the Next's own and &0B as Zilog's, with the prescaler and burst mode.
- **Interrupts.** The ULA's, one at any line, and four timers' (ports &183B to &1B3B); as a pulse, or with a vector for
  each (register &C0).
- **Sound.** Three AYs or YMs on ports &FFFD and &BFFD, in stereo or mono; four DACs on the ports of the Soundrive,
  the Covoxes and the SpecDrum; the beeper.
- **Controls.** The 58 keys, two joysticks (Sinclair, cursor, Kempston, Mega Drive pads), the Kempston mouse.

The machine answers as an emulator (register &00 is &08) with core 3.02.04.

## 4. `.nex` programs

A program goes in slot `program`. The machine then starts again at 28 MHz, lets the ROM set up BASIC's variables for 40
frames, and does what NextZXOS's loader does: palettes, loading screen, banks, stack, and a jump to the program. The
reset button starts the program again.

The format is as the SpecNext wiki describes it. The description leaves open the following, so they are Vitrine's
choice: 28 MHz and register &08 at &DA (contention off, DACs and three AYs on) at the start, interrupts off in mode 1,
and IY at BASIC's variables. A file cut short before one of its banks is refused.

A program that reads more from its own file or from the card can't yet: nothing answers its calls to esxDOS.

## 5. Firmware

`specnext.rom48`: the 48K Spectrum's ROM, which comes with Vitrine. It stands in for all four ROMs until NextZXOS is
there.

## 6. Software to try, and its terms

Kept in `tests/data/local/specnext`, never committed. All came from public pages on 2026-12-24.

| File | From | Terms |
|---|---|---|
| `nex/pasta80-tetris.nex` | github.com/mikedailly/Pasta80_Tetris | MIT, as GitHub shows it |
| `nex/next-kong-part1.nex`, `nex/next-kong-rainbow.nex` | github.com/jonas-winkler/next-kong | MIT, as GitHub shows it |
| `nex/golem-next-1.5.0.zip` | github.com/malandante/golem-next | MIT, as GitHub shows it |
| `nex/RedPlanet_Next_v1.0.0_EN.zip` | github.com/salvakantero/RedPlanet_Next_EN | GPL-3.0, as GitHub shows it |
| `sd/sn-emulator-26.11a.zip`: System/Next 26.11a, a card's image of 1 GB with `enNextZX.rom` and `enNxtmmc.rom` | specnext.com/latestdistro | The Next License: exact copies of the whole may be passed on free of charge, never sold; each part's own licence goes first; the ROMs are Amstrad's and Sky's, for emulators by their permission |

## 7. Not done

- **The SD card, divMMC, NextZXOS, the Multiface and NMIs**: the next stage.
- **The clock chip, the UARTs (WiFi and the Pi), the expansion bus**: nothing answers there.
- **Contention** at 3.5 MHz is for memory only, not for ports.
- **The tape**: no input.
- **The AY's left and right mutes** (bits 6 and 5 with the chip's number) do nothing.
- **Writes to Layer 2's memory** show from the next stretch of the picture that is drawn, not to the pixel.

## 8. References

- MAME `src/mame/sinclair/next/` and `screen_ula.cpp` (BSD-3-Clause, Andrei I. Holub), ported:
  [what comes from which file](../src/cores/specnext/README.md).
- The SpecNext wiki: the `.nex` format.
