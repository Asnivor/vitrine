<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Reality Display Processor

`Processor` owns the DPC registers, list cursor, pending start and incomplete
command. The motherboard fetches one doubleword per event from RDRAM or SP
DMEM. The current three-CPU-clock interval is provisional.

The renderer receives a complete command with `submit`. Its `finish` call
must leave RAM current before a Full Sync interrupt. The first software
implementation completes all writes inside `submit`, including hidden bits.

* `spans.h` decodes rectangles and triangles, walks edges and computes coverage.
* `texture.h` handles TMEM, palette loads, perspective division, mipmap levels
  and point or triangular filtering. Copy mode reads four raw halfwords per
  group and uses the lane number to select a palette bank. YUV16 sampling
  selects separate filter triangles for chroma and luma.
* `combiner.h` decodes SetConvert and evaluates colour and alpha equations
  for one or two cycles.
* `blender.h` handles coverage modulation, blending and dither.
* `software.h` applies depth tests and writes the framebuffer.

The arithmetic follows the MIT-licensed parallel-rdp shaders where indicated.
See the [machine notes](../../../../docs/n64.md) for accuracy gaps and local results.
