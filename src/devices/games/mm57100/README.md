<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MM57100

National Semiconductor's TV Game Circuit of 1976: tennis, hockey and handball in colour. The `mm57100` core is the console
with it ([docs/mm57100.md](../../../../docs/mm57100.md)).

`Mm57100::run_frame()` plays one frame from the state of the pins. It leaves a picture of the colours that the video and chroma
pins give, one dot for each of the chip's clocks, and the audio pin's level on every line.

## Origin

Vitrine's own code, from the data sheet in National's *MOS/LSI Databook* of 1977, pages 4-37 to 4-47. No die has been read
that we know of.

| What | From |
|---|---|
| Games, rules, colours, sizes, the two speeds, the wait before a serve, nine parts of a bat, the sound's pitch and length, the paddles' travel | the data sheet |
| Lines and clocks | worked out from the sheet's inches: a line of 1/15 inch and a clock of 0.4 fit all of them, and figure 6's "lines 48 to 232" |
| The first speed, the angles, where bats and forwards stand, how fast the forwards move, the digits' shapes, which edge makes a bat smaller | guessed |

`tests/` is under `[mm57100]`.
