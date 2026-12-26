<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NEC uPD7220 graphics display controller

`Upd7220<Memory>`: the GDC of the NEC PC-98 (two of them: one for text, one for graphics) and of many other machines of
the 1980s.

**Sources**
- The figures' steps and the layout of the parameters come from MAME's `src/devices/video/upd7220.cpp` (BSD-3-Clause).
- NEC, *uPD7220 GDC Design Manual*, version 3 (1982), for the mixed mode: a line of an image partition is shown once,
  whatever the height of a row of characters.
- NEC, *uPD7220/7220A User's Manual* (1985), for the FIFO, the drawing cycle and the drawing-in-blanking mode.
- Neko Project II (`io/gdc.c`, `vram/makegrph.c`), for what the PC-98's software sees.

**What it models**
- The 16-byte FIFO with its direction, the status bits, and every command but DMA.
- Drawing in its own time: one read-modify-write cycle of four clocks a dot or word, only while the picture is blanked if
  the mode says so. The status shows drawing until it is done, and the FIFO waits behind it. A state can be taken in the
  middle of a figure.
- Dots, lines, arcs, rectangles, and characters and area fills, upright and slanted, with their zoom.
- The display's address for each line, with its partitions, row height and pitch, latched once a field.

**What it leaves out**
- DMAR and DMAW (no PC-98 program uses them: the board has no channel for them), the light pen, and the uPD7220A's
  extra bits.
- How many clocks the command processor really takes over each command and parameter, which NEC doesn't say. It is none
  unless the board sets `entry_clocks`: the Rainbow's does, because Digital's test of its graphics card expects 28
  commands sent 1.7 us apart to fill the FIFO.

The board makes the raster, adds the two sync bits to the status, and gives the memory.
