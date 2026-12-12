# TMS9918A video display processor

Texas Instruments' TMS9918A family: the TMS9918A and TMS9928A (60 Hz) and the TMS9929A (50 Hz), and the
original TMS9918 (without Graphics II). First used by the Memotech MTX (a TMS9929A, `src/cores/mtx`); made to
serve the MSX, ColecoVision and SG-1000 too.

## Where it comes from

Vitrine's own, written from:
- TI's *TMS9918A/TMS9928A/TMS9929A Video Display Processors* data manual (the registers, the four modes, the
  tables, sprites and their limits, the status register, the frame layouts, the colour levels);
- Sean Young's *TMS9918A* notes (the undocumented behaviour: the Graphics II table masks, the status
  register's sprite number, the read-ahead);
- MAME's `src/devices/video/tms9928a.cpp` (BSD-3-Clause; Sean Young, Nathan Woods, Aaron Giles, Wilbert Pol,
  hap), read for the undocumented mixed modes (text and multicolour with M3, and M1 with M2) and the 99xx
  colour/pattern mask rule;
- the VRAM access slots the openMSX team measured on a real TMS9918 (published in openMSX's
  `src/video/VDPAccessSlots.cc`): the positions only, which are measurements. No code was taken.

The palettes: the data manual's luminance and colour-difference levels taken to RGB at unit gain (the default),
MEMU's (Andy Key's, public domain), and the luminance alone.

## The model

- **Time** is the chip's dot clock (its crystal / 2), an absolute count; a line is 342 dots, a frame 262 lines
  (60 Hz) or 313 (50 Hz). Line 0 is the first top-border line: 27 border lines above the display at 60 Hz (51 at
  50 Hz), 192 display lines, 24 below (51). In a line: 13 dots of left border, 256 of display, 15 of right border,
  then the blanking. The picture is the borders and the display, 284 wide, drawn as colour numbers
  (`colour_indices()`, the backdrop's put in for colour 0: what a TV's decoder needs) and given the palette's
  colours when `pixels()` is asked for.
- **Lazy.** Each port access carries its dot and runs the chip up to it; the machine runs it to `next_event()`
  (the frame flag, an access waiting) and to the end of its frame.
- **The picture** is drawn as the raster goes, a pattern column at a time: a column's name, pattern and colour
  are read as the raster reaches it, so a register or VRAM change in mid-line shows from the next column.
- **Sprites** for each display line are looked up at dot 280 of the line before (after its display): the
  attribute table is scanned until Y = 208; a sprite at Y shows from line Y + 1 (Y above 224 is above the top);
  the first four on the line show, a fifth sets 5S and its number (else the number is the last sprite looked
  at); 8x8 or 16x16, magnified or not; the early clock bit moves a sprite 32 dots left. The lower-numbered sprite
  is in front; colour 0 shows nothing but still collides. A collision sets C as the raster passes its pixel.
- **The frame flag** F is raised at dot 300 of the last display line; with IE (register 1 bit 5) it is /INT.
  Reading the status clears F, 5S and C and the control port's byte latch. A read at the very dot F is raised
  reads it clear and loses it (the chip's race).
- **The CPU's VRAM accesses** go through the chip's one-byte buffer and wait for its next free access slot, at
  least 4 dots after the request: in the display of the graphics modes one slot every 32 dots (about 6 us), more
  in multicolour, one per character in text mode, and every 2-4 dots in the borders and with the display
  blanked. A second access before the first is served loses the first: one access is made, with the latest data
  (`lost_accesses()` counts them). `set_ideal_timing(true)` serves every access at once.
- **The control port**: the first byte goes into the address's low byte at once; the second sets the high bits
  and either writes a register (bit 7) or sets up a read (bit 6 clear: the chip reads ahead) or a write.
- Not modelled: the 4K/16K address remapping of register 1 bit 7 (the chip is always wired for 16K-bit DRAMs
  here), external video (register 0 bit 0), and the sprite "ghosts" of Graphics II with fewer than three pattern
  tables.

## Tests (`tests/`)

`tms9918_tests.cpp`: register and VRAM access through the ports, the read-ahead, the frame flag's line and the
interrupt, the frame lengths, each mode drawn (Graphics I and II, multicolour, text) with the Graphics II masks,
sprites (the fifth sprite and its number, collisions, the Y = 208 terminator, the early clock, magnification),
the access slots (accesses too close together lost in the display, kept in the border), the status read race,
and a state round-trip.
