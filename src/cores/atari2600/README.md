<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Atari 2600

What the core does, how it was checked and what is open is in [`docs/atari2600.md`](../../../docs/atari2600.md).

| File | What |
|---|---|
| `atari2600.cpp` | the console: bus, clock, frames, switches, settings |
| `cartridge.{h,cpp}` | every kind of cartridge, with the DPC and the Supercharger |
| `recognise.{h,cpp}` | which kind an image is and which controllers it wants |
| `controllers.{h,cpp}` | sticks, paddles, keypads, driving controllers, Genesis pads and booster grips |
| `palettes.h` | the colours of NTSC, PAL and SECAM |

The picture and the sound are `src/devices/video/tia/`, the ports, timer and RAM's chip `src/devices/io/mos6530/`. `tests/` has
`[atari2600]`; the tests with real cartridges skip where the local data isn't.
