<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# CDIC

Philips' CD Interface Controller (IMS66490) of the first CD-i players. It reads the disc into 15K of memory and plays the sound. Ported from MAME
(`src/mame/philips/cdicdic.cpp`, BSD-3-Clause, @ db241df3f0).

- **Reading**: the disc's contents, plain sectors, sound tracks, or "mode 2" sectors of one file, picked by their channel. Each goes into one of two
  places in the memory in turn, with twelve bytes of subcode after it; sound sectors for the listener go into two more.
- **Sound**: from a sound track, from the sectors as they come ("real time"), or out of two places in the memory that are played in turn. The packed kind
  is decoded by [`XaAdpcm`](../../../sound/xa_adpcm/README.md). `next_sample()` gives the samples out at `sound_rate()`.
- **Interrupt** and its vector: when a sector is in, and when one of the memory's places has been played.
- **DMA** is the machine's to do when `kTransfer` is written, with `ram_word()` and `set_ram_word()`.
- `tick()` is called 75 times in a second: reading is never faster, and searching always takes six sectors' time.
- **Left out**: the raw subcode of CD+G discs, which images don't hold; the time a search takes by its distance.

Tests: `[cdic]`.
