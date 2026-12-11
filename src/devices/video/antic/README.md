<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# ANTIC (C012296)

Atari's display list processor, the 8-bit computers' (and the 5200's) video DMA chip: it runs the beam, fetches the
display list and the playfield, turns the playfield into GTIA's colour codes, fetches the player and missile
graphics for GTIA, steals the CPU's cycles for all of it (HALT), holds the CPU for WSYNC (RDY) and raises the
display list and vertical blank NMIs.

**Ported from:** Altirra 4.40 by Avery Lee (GPL-2.0-or-later), `src/Altirra/source/antic.cpp`: the display list
sequencing (the row counter and its vertical scroll stop, LMS and jumps, JVB), the DMA cycle map (missile DMA at
cycle 0, the instruction at 1, players at 2-5, addresses at 6-7, the playfield's fetch rates and start cycles for
each width and HSCROL, character data three cycles after the names, the nine refresh cycles pushed along by the
playfield, nothing real after cycle 105), the decode delays (bitmap data displayed four cycles after its fetch,
character data three), VCOUNT's increment and wrap, NMIST and NMIRES, and the NMI's early and late enables at cycles
7-9. Restructured as Vitrine's own per-cycle chip: the machine calls `step()` each cycle and the playfield is decoded
straight into GTIA's line buffer as it is fetched.

## What it does

- **Lines:** 114 cycles; 262 lines (NTSC) or 312 (PAL); the display from line 8 to 247; `take_frame_end()` as the
  beam reaches line 248.
- **DMA:** `step()` returns true for a cycle the CPU loses. Reads go through the machine's `Bus` (its own view of
  memory: the 130XE's ANTIC bank).
- **Modes:** all fourteen (2-F): the character modes with CHACTL's inverse, blank and reflect, mode 3's descenders,
  modes 4/5's fifth colour; the bitmap modes at their resolutions; horizontal and vertical fine scrolling;
  narrow, normal and wide playfields.
- **WSYNC:** `take_wsync()` as it is written (the machine pulls RDY); `wsync_release()` at cycle 105 (the next line's
  when written at 104).
- **Not modelled:** "abnormal" DMA (playfield timing changed mid-line), virtual DMA's bus capture beyond a simple bus
  value, the bugged vertical blank of high-resolution modes.

## Tests

`tests/antic_tests.cpp`: a display list of each mode drawn through a test bus, the DMA cycles of a mode 2 line, the
NMIs' cycles, WSYNC's release, VCOUNT.
