# SAA5050

The Mullard/Philips SAA5050 teletext character generator: the BBC Micro's mode 7.

## What it does

- **Input:** a byte a microsecond, from the 6845's fetch.
- **Output:** six half-dots each half-microsecond, at 12 MHz.
- **Character rounding:** the 5 × 9 font is smoothed to 10 × 18 by filling where a diagonal joins two
  rows, as the chip does. Graphics characters aren't rounded; "blast-through" capitals in graphics
  mode are.
- **The control codes:**
  - alphanumeric and graphics colours;
  - contiguous and separated graphics;
  - held graphics;
  - double height (the second row of a pair draws the glyphs' lower half);
  - flash (a 64-field cycle, off for 16), steady;
  - conceal;
  - black and new background.
- **The chip's pipeline:** output lags the input by two characters.
- **CRS (character rounding select):** chooses which of the two rounded rows a line draws. On the BBC
  it is the 6845's field parity in interlace sync and video mode, so the two fields interleave as on
  the tube. Without interlace the even row is drawn, and the monitor doubles it.

## Origin

b2 by Tom Seddon (github.com/tom-seddon/b2), `src/beeb/src/teletext.cpp`, GPL-3.0.
- b2 draws both rounded rows on every field; here CRS picks one, and the Cub's interlaced rows show
  both.
- **`saa5050_font.inl` is b2's character table:** hand-drawn from the datasheet, one `ROW()` per line.
  It is **not a dump of the chip's ROM** (Philips' data), which docs/bbcmicro.md rules out.

## The other chips of the family

The SAA5051 to SAA5057 have other nations' letters. `Saa5050(characters)` takes such a chip's character generator, dumped
(960 bytes: 96 characters of ten rows of five dots). The Luxor ABC 800 C has an SAA5052, with Sweden's.

## In the BBC core

- The machine latches the teletext byte (IC15) a microsecond before the chip takes it, as b2 does.
- It sets bit 6 outside the display, and calls `start_of_line`, `end_of_line` and `vsync` on the
  6845's edges.
- It turns each six half-dots into eight 16 MHz pixels by area: the 12-to-16 resampling a CRT's
  bandwidth does.
