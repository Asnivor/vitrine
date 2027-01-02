<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Reality Display Processor

`Processor` owns the DPC registers, list cursor, pending start and incomplete
command. The motherboard fetches one doubleword per event from RDRAM or SP
DMEM. The current three-CPU-clock interval is provisional.

The renderer receives a complete command with `submit`. `Software` carries it
out at once, hidden bits included. `Drawing` wraps it and can put the work on
up to four threads, each with a `Software` of its own that draws every fourth
line. It keeps, for every 4 KiB of memory, the number of the last command that
reads and writes it. The motherboard calls `before_read` and `before_write`
ahead of its own accesses and so waits only for the commands that matter.
RAM always reads as if every command had been carried out on the spot.

* `spans.h` decodes rectangles and triangles, walks edges and computes coverage.
* `texture.h` handles TMEM, palette loads, perspective division, mipmap levels
  and point or triangular filtering. Copy mode reads four raw halfwords per
  group and uses the lane number to select a palette bank. YUV16 sampling
  selects separate filter triangles for chroma and luma.
* `combiner.h` decodes SetConvert and evaluates colour and alpha equations
  for one or two cycles.
* `blender.h` handles coverage modulation, blending and dither.
* `software.h` applies depth tests and writes the framebuffer.
* `drawing.h` shares the lines out to threads and waits for them where needed.
  Whoever shows the picture hands it a job (`look`), which another thread does
  once the commands that drew those pages are through.

The arithmetic follows the MIT-licensed parallel-rdp shaders where indicated.
See the [machine notes](../../../../docs/n64.md) for accuracy gaps and local results.
