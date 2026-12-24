<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# VERA

The Commander X16's Versatile Embedded Retro Adapter, by Frank van den Hoef: an FPGA with 128K of memory. It makes the
picture (640 by 480 for VGA, composite or RGB), sixteen voices of sound and a stream of samples, and has the SPI port of
the SD card.

| File | What |
|---|---|
| `vera.*` | The registers, the beam, the interrupts and the SPI port |
| `vera_fx.cpp` | The two data ports, with the "FX" features of firmware 0.3.1 and later |
| `vera_draw.cpp` | Layers, sprites and the line that is put together from them |
| `vera_sound.*` | The voices and the samples |

**Ported from** the Commander X16 emulator (github.com/X16Community/x16-emulator, 2-clause BSD, Michael Steil and Frank
van den Hoef): `src/video.c`, `vera_psg.c`, `vera_pcm.c` and `vera_spi.c`. The programmer's reference guide's chapters 9
to 11 were read with it.

## The model

- **Time** is the 25 MHz dot clock. The machine calls `run_to()` when `next_event()` is reached and before an access.
- **Lines** are drawn as the emulator draws them: a line with the layers' registers as they were at the start of the line
  before, the vertical scroll of its own, and what puts the line together (borders, scale, which layers show, palette) as
  it is when the beam is there. A write to those draws the line up to the beam first.
- **Sprites** share 801 clocks a line, and the ones there is no time for aren't drawn. They are drawn even when the host
  skips the picture, for the program sees their collisions.
- **The television modes** count half lines of 794 dots; the two fields weave into the 480 lines, or without interlacing
  each fills both.

**Changed from the emulator:**
- A layer is drawn once a line, not at each write in the middle of it.
- With the output off the picture is black, as a monitor without a signal; the emulator shows blue.
- The borders of composite and RGB pictures aren't darkened.
- A palette change in the middle of a line shows from there on.
- Cache writes reach the palette, sprites and voices.
- The SPI port has its slow clock.

**Tests** (`tests/vera_tests.cpp`): the data ports, the version, line and frame interrupts, a text line, a sprite and its
collision, samples running out, FX's cache and multiplier, and a state.
