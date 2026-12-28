<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# General Instrument AY-3-8500 / AY-3-8550

The one-chip TV game of 1976: "Ball & Paddle". A 2.012160 MHz clock, 128 clocks a line and 312 lines a frame (the
AY-3-8500) or 262 (the AY-3-8500-1), and inside it the sync and the raster, the bats, ball, boundaries, scores and
rifle target, the game logic, and the three tones on one pin. The AY-3-8550 and AY-3-8550-1 are pin compatible and
add horizontal bat motion and a composite picture output.

`Ay38500` is written for Vitrine from General Instrument's 1978 data book ("Ball & Paddle", AY-3-8500 pages 4 to 15
and AY-3-8550 pages 16 to 24). No code was taken from any emulator or HDL core. Every position, size, speed and tone
comes from the data sheet's figures; what it leaves open is listed in `docs/pong.md` and repeated in the comments.

## The model

- **Time.** One clock is 0.497 us. The caller sets the input pins as the machine's switches and paddles do, then calls
  `clock()` once a clock: it returns the output pins as bits (sync, ball and rifle target, left player, right player,
  score and field, sound, and the 8550's composite) and advances the chip. `render_line()` does a line of 128.
- **Pins in.** Game select (the six pins 18 to 23 as a `Game`), bat size, ball speed, rebound angles, automatic or
  manual serve, the serve, reset, shot and hit pulses, the two bats' vertical lines (as the RC one-shots give them)
  and, on the 8550, their horizontal positions and the horizontal-motion select.
- **State.** Everything that changes is in `sync_state()`, including the seeded linear-feedback generator that makes
  the serve direction, the serve angle and the rifle target's bounces (the data sheet calls them arbitrary or random
  and gives no circuit).
- **Integers only**, no allocation, no virtual calls, no floating point, no `std::function`.

## Not done

- The seventh game that the chip plays with no select pin grounded (called "Handicap" elsewhere): the data sheet does
  not describe it; with no pin grounded the decoder gives tennis.
- The external circuits of the data book: the random speed/angle logic of figure 13, the grey background of
  figure 16, the four-player configuration of figures 17 and 18, the VHF modulator, and the AY-3-8515 colour
  converter (the core applies its colour table itself).
- The AY-3-8610 "Superstar" and its relatives.

## Tests

`tests/ay38500_tests.cpp` (`[ay38500]`): the frame and line lengths on both versions; sync and blanking; each game's
field, boundaries, bats and score digits at figure 1's lines and clocks; bat sizes; seven-segment scores; the ball's
step for each speed and angle; each quarter of a bat in two- and four-angle modes; the top and bottom reflections;
scoring to 15 and the stop; soccer's goal openings; practice's hits and misses; squash's alternating turns; manual
serve; the three tones' frequencies and length; both rifle games; the 8550's fixed baselines, horizontal motion and
composite pin; and state round-trips.
