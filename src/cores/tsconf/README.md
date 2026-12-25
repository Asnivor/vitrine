<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# ZX Evolution, TS-Configuration

NedoPC's Spectrum in an FPGA with TS-Labs' configuration of it (core id `tsconf`).

- `tsconf.cpp`: the memory, the ports, the registers, the interrupts, the drives and the factory.
- `video.{h,cpp}`: the four kinds of plane, the two planes of tiles, the sprites and the palette.
- `dma.h`: the DMA's tasks.
- `gluk_clock.h`: the clock with a battery, which also has the PC keyboard's codes.
- `key_map.h`: what a PC's keys press on the Spectrum's keyboard.
- `tests/`: needs the local ROM and programs, and is skipped without them. `tests/roms/tsconf` needs neither.

The `.spg` programs are read by `devices/storage/snapshot/spg`. The design, settings, firmware and open items are in
[`docs/tsconf.md`](../../../docs/tsconf.md). Parts are ported from MAME (BSD-3-Clause); see `THIRD-PARTY-NOTICES.md`.
