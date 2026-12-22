# CRT-like motion

Backlog 42. View > Settings > **CRT-like motion**, for displays of 100 Hz and more. Off by default.

## Why

A flat panel holds each frame until the next, so an eye following a scroll sees it smeared over the distance moved. A tube
lit each row for a moment as the beam passed: the picture was dark in between and moving things were sharp. With several
refreshes for each frame, the panel can show the frame a piece at a time as the beam would have.

## How

- `host/video/beam.h` has the sum, `shaders/beam.frag.hlsl` does it for each point. A row is lit from when the beam passes
  it, at the display's full brightness, for as long as its own brightness takes: a dim point for a fraction of a refresh, a
  white one for the whole frame. A refresh shows the part of that light that falls within it.
- The light over a frame is then exactly the frame's, so nothing gets darker (**Bright**), whatever the refresh rate, and it
  needn't be a whole multiple of the machine's. The price is that bright things keep more of their smear than dim ones.
  **Sharp** and **Sharpest** give 55 % and 30 % of the light, all of it sooner.
- `BeamClock` keeps the refreshes' times joined up, half a frame behind the newest frame, with frames coming from a
  thread with a clock of its own. This adds half a frame of delay.
- The pass draws the frame at its own size, before scaling, scanlines, the mask and the bezel, which go on as before. The light
  on the bezel's surround doesn't flicker.
- It is on only in play at a steady speed with the display's sync. Menus, pause, fast-forward and recordings show whole
  frames. The three-frame history and the pass cost nothing worth measuring next to the rest.

The idea is known from Blur Busters' work on CRT beam simulation; this is our own sum and code, with nothing taken from theirs.

## Trying it without such a display

`vitrine --beam <n>` draws as if the display made `n` refreshes a frame. At 60 Hz it flickers and is of no use to play with, but
`--capture` then shows one refresh.

## Open

- **Nobody has seen it on a fast display yet**: the development machine's is 60 Hz.
- HDR output, for more light in less time.
- Displays with a variable refresh rate, where the refreshes aren't evenly spaced.
- An LCD shown the same half of a frame on every second refresh for a long time can keep a faint image for a while, on exact
  multiples (120 Hz with a 60.0 Hz machine). The machines' rates are seldom exact, which avoids it.
