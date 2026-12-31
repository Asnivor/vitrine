<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PlayStation

See [the machine notes](../../../docs/psx.md) for firmware and measured results.

* psx.cpp connects the model, program slot, debug domains and frame interface.
* board.cpp owns the CPU bus, write queue, scanout and conversion between
  processor clocks and the video oscillator. Keep device times in this clock
  domain when adding register accesses or DMA requests.
* dma.inl arbitrates a word at a time. The board supplies request lines,
  bus costs and data. A pending list resumes between nodes.
* timers.cpp receives system clocks, dot clocks and horizontal and vertical
  blanking edges.
* serial.cpp times bytes and acknowledgements. ports.cpp handles pad,
  multitap and memory card transactions. controls.cpp samples host inputs.
* cdrom.cpp schedules commands and sectors from Vitrine's disc reader. How the head holds its place, and how long restarts
  and short seeks take, follows Mednafen (beetle-psx-libretro @ 942961947767 `mednafen/psx/cdc.c`, GPL-2.0-or-later).
  xa.cpp decodes and resamples XA audio. The SPU mixes it with the voices.
* mdec.cpp decodes compressed image blocks and supplies the output DMA.
* models.h maps firmware, drive identification, region and GPU revision.
* program.cpp parses executables and installs them at BIOS shell entry.
  The local tests copy a board at this entry so each program starts from
  the same initial state.

Run [r3000] and [psx] for regressions. The [.psxtiming] comparisons report
remaining hardware differences separately.
