<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sega 315-5124, 315-5246 and 315-5377

Sega's video chips of the Mark III (1985), the Master System and the Master System II: the TMS9918A's modes, and a fourth of Sega's own with
32 of 64 colours, tiles of 16 colours that can be turned both ways, scrolling, eight sprites on a line and an interrupt by a line counter. The
tone generator that is inside them too is `devices/sound/sn76489`, with Sega's noise.

## Where it comes from

Written for Vitrine after MAME's `src/devices/video/315_5124.cpp` (BSD-3-Clause; Wilbert Pol, Enik Land), which gathers what tests on real chips
found: when in a line each thing happens, the bits of the table addresses that the old chip gets wrong, the levels of the colours, the dots left of a
scrolled picture. No code of its drawing was taken: that draws whole lines, this one a column at a time.

## The model

- **Time** is the chip's dot, an absolute count. A line has 342, a frame 262 lines or 313. A line begins with its sync and a frame with the
  vertical sync; the visible part has 284 dots from dot 50 and 243 lines (294 at 50 Hz) from line 16.
- **Lazy.** Each access carries its dot and runs the chip there first. The machine calls `run_to()` at `next_event()`, and at its frame's end.
- **In a line**: at dot 22 the horizontal scroll is taken over, at 24 the frame's flag and the sprites' overflow are raised, at 25 the switch that
  blanks the picture is looked at, at 26 the line counter's interrupt comes. The vertical scroll is taken over once a frame.
- **Drawing** reads each column's name and pattern as the beam reaches it. The sprites of a line are looked up at its start.
- **The counters.** `read_line_counter()` is the line from the picture's first; `read_dot_counter()` is what the counter across was at the last
  `latch_dot_counter()`, which a rising TH pin of a controller port brings about.
- **The two chips.** The old one masks its tile and name addresses by registers 2, 3 and 4 in Sega's mode, and doubles only the first four sprites
  across; the new one has pictures of 224 and 240 lines.
- **The Game Gear's** is the new one with 32 colours of twelve bits, which take two bytes each, and which its old modes use as well. Its events come
  one to five dots later in the line. `set_master_system()` gives it that console's colours. It draws the whole picture; the machine shows the middle.

## Left out

- The Mega Drive's chip in this one's mode.
- Slots for the processor's accesses: every access works at once. Programs that write too fast for the real chip aren't punished.
- Sprite tables changed in the middle of a line show from the next.

`tests/` has `[sega315]`.
