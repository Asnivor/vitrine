<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Pong consoles (`pong`)

**Status:** working and tested. The `pong` core runs General Instrument's AY-3-8500 and AY-3-8550 one-chip TV games
(shared device `devices/games/ay38500`) with six models: Coleco's Telstar, six-game consoles at 625 and 525 lines
with the two rifle games, a colour console with the AY-3-8515's palette, and two-axis consoles with the AY-3-8550.
Every position, size, speed, angle and tone comes from General Instrument's 1978 data book; the places where the data
sheet is silent are listed under [Choices where the data sheet is silent](#choices-where-the-data-sheet-is-silent).
The tests `[ay38500]` and `[pong]` pass, as do `[allcores]` and the `[testrom]` core check. Left out: Atari's Home
Pong and Super Pong (the reference has too little to model honestly), the undocumented seventh "handicap" game, the
external random-speed, grey-background and four-player circuits, and the launcher's model cards and site screenshots
(they need the network).

## The chip as emulated

The AY-3-8500 (625 lines) and AY-3-8500-1 (525 lines) are the same chip with a different line count; the AY-3-8550
and AY-3-8550-1 add horizontal bat motion and a composite output. The model is `devices/games/ay38500`.

### Clock, line and frame

- **Clock:** 2.012160 MHz (pin functions, page 6): one clock is 0.497 us, and the data sheet's unit of horizontal
  position, 1 us, is two clocks (notes to figure 1, page 7).
- **Line:** 128 clocks, 64 us (figure 1, page 7; figure 2, page 7).
- **Frame:** 312 lines, 39,936 clocks on the 625-line part and 262 lines, 33,536 clocks on the 525-line part (notes
  to figure 1). That is 50.385 Hz and 60.000 Hz; 600 frames give 11.91 s of sound at 625 lines (the "12 at 50 Hz")
  and 10.00 s at 525 lines.
- **Blanking:** from line 306 (625) or 258 (525) to the end of the frame (figure 1, page 7); horizontally the
  retrace is from 58 us to 64 us (clocks 116 to 127). The picture is the rest: clocks 0 to 115 of lines 0 to 305 or
  0 to 257.
- **Sync (pin 16):** low for 4 us (8 clocks) each active line, at clocks 116 to 123, inside the retrace (figure 2,
  page 7); low for the whole of each blanking line, which is the 256 us (4 lines) of the 525-line part and 384 us
  (6 lines) of the 625-line part (figure 2; figure 1's blanking lines).

### Positions and sizes

Horizontal positions in microseconds from the start of the line (figure 1, page 7, for the AY-3-8500; figure 3,
page 19, for the AY-3-8550; 1 us = 2 clocks):

| Thing | AY-3-8500 | AY-3-8550 | Figure |
|---|---|---|---|
| Field, left mark | 13.5 us | 13.5 us | 1 / 3 |
| Left goalkeeper bat | 14.5 us | 14.5 us | 1 / 3 |
| Left forward bat (soccer, the right player's) | 22.5 us | 22.5 us | 1 / 3, 4 |
| Left player's score (two digits) | 24.0 to 29.0 us | 24.0 to 29.0 us | 1 / 3 |
| Centre line | 31.5 us | 31.5 us | 1 / 3 |
| Right player's score (two digits) | 33.0 to 38.0 us | 33.0 to 38.0 us | 1 / 3 |
| Left-hand squash bat | 39.5 us | 40.5 us | 1 / 3 |
| Right forward bat (soccer, the left player's) | 40.5 us | 40.5 us | 1 / 3, 4 |
| Right-hand squash bat | 40.5 us | 41.5 us | 1 / 3 |
| Right goalkeeper bat | 48.5 us | 48.5 us | 1 / 3 |
| Field, right mark | 49.5 us | 49.5 us | 1 / 3 |

The 8550 positions marked with an asterisk in its figure 3 are those shown when horizontal motion is not selected; its
right-hand squash bat is 1 us further right than the 8500's. The field's left mark is 0.5 us wide (one clock) at
13.5 us and the right mark at 49.5 us; the centre line is a solid 0.5 us line. The top and bottom boundaries are
dashed: a 0.5 us field mark every other clock, which is the data sheet's "dashed field lines" note (figures 1 and 3)
and what the real consoles' screenshots show. In soccer the left and right marks have a gap for the goal mouth; in
squash and practice the left mark is a solid wall from the top boundary to the bottom boundary and there is no centre
line, right mark or goal; in tennis there are only the top and bottom boundaries and the centre net; the rifle games
draw no field.

Vertical positions in lines (figure 1, page 7):

| Thing | 625 lines (AY-3-8500) | 525 lines (AY-3-8500-1) |
|---|---|---|
| Top boundary (two lines) | 44 to 45 | 42 to 43 |
| Score rows start, pitch, height | 50, every 6 lines, 30 lines | 48, every 4 lines, 20 lines |
| Goal openings | 96 to 222 | 82 to 192 |
| Bottom boundary (two lines) | 274 to 275 | 232 to 233 |
| Blanking begins | 306 | 258 |
| Lines a frame | 312 | 262 |

Sizes (the table on figures 1 and 3):

| Thing | Width | Height |
|---|---|---|
| Bat | 0.5 us (one clock) | 14 lines (small) or 28 lines (large) |
| Ball | 1.0 us (two clocks) | 5 lines |
| Rifle target | 2.5 us (five clocks) | 14 lines |
| Field mark | 0.5 us (one clock) | 2 lines |
| Score (one player's two digits) | 5.0 us (ten clocks) | 30 lines on the 625-line part, 20 on the 525-line part |

The score digits are seven-segment figures, two side by side in each 5 us field (24 to 29 us and 33 to 38 us), each
2.5 us wide: a tens digit (blank below ten) and a units digit. Each digit's five rows fill the 30 or 20 lines in five
bands (6 lines each on 625, 4 on 525); its vertical bars are two clocks wide with a one-clock gap. The data sheet
gives only the whole 5 us by 30 or 20 lines box; the seven-segment shapes and the split between the two digits are
read from its pictures (figures 3 to 8) and from screenshots of the consoles.

### Output pins

`clock()` returns the pins as bits, a set bit being a high output:

- **pin 16, sync**, active low as described above;
- **pin 6, ball**: the ball in the ball games; in the rifle games the target is on this pin (the data sheet does
  not say which pin carries the target; the AY-3-8515's four video inputs leave only the ball input for it);
- **pin 10, left player** and **pin 9, right player**: the bats. On the AY-3-8550 they also carry the player's own
  score and, in squash, the ball when it is that player's turn (page 18);
- **pin 24, score and field** on the AY-3-8500: the field, and the score digits when shown. On the AY-3-8550 it is
  the field alone, and the score is in the players' outputs;
- **pin 3, sound**: a high pulse during the tone;
- **pin 28, composite** on the AY-3-8550 only: the sum of all the picture data (page 18).

The core makes its picture from these: black and white, any video pin white (the plain black-and-white system's
summed output); for the colour console, the AY-3-8515's table. The 8550's composite pin is included in the
black-and-white mix.

### The ball

- **Speed:** slow, 0.5 us (one clock) a frame horizontally, or fast, 1 us (two clocks) a frame (pin 7, page 6; figure
  11, page 12).
- **Rebound angles (figure 11, page 12):** two-angle mode, plus or minus 20 degrees; four-angle mode, plus or minus
  20 and plus or minus 40 degrees. Vertically that is, in lines a frame:

  | | 2 angles | 4 angles |
  |---|---|---|
  | Slow | ±1 | ±1 (shallow) or ±3 (steep) |
  | Fast | ±2 | ±2 (shallow) or ±5 (steep) |

- **A bat's four sections (page 8):** each bat is divided into four adjacent sections of equal length; the section
  that hits chooses the new direction, "the direction does not depend upon the previous angle of incidence". In
  four-angle mode the top section sends the ball steeply up, the next shallowly up, the third shallowly down and the
  bottom section steeply down. In two-angle mode the top two sections are summed (shallow up) and the bottom two
  (shallow down), "only the two shallower angles are used" (page 8). With 14-line bats, four sections of 3.5 lines
  cannot be exact: the ball's centre line is taken across the bat's height, which gives 4, 3, 4 and 3 lines.
- **Top and bottom boundaries:** the ball assumes the angle of reflection and continues in play (page 8), with the
  boundary tone. It reflects when its top line reaches the top boundary's first line or its bottom line the bottom
  boundary's last line.
- **Tennis:** the ball passing a bat's side off the field (the goal line at the field's mark) scores for the other
  player.
- **Soccer (pages 9, figures 4, 4a and 4b):** each player has a goalkeeper at his own goal line and a forward in the
  opponent's half; each player's single bat input moves both his bats to the same line. A goalkeeper sends the ball
  back away from his goal. A forward sends the ball towards the goal it attacks from either side: a ball coming
  from behind it is directed on towards that goal, one coming out of that goal is turned back towards it (figure
  4a), each at the angle of the bat section that hit it. A ball reaching a goal line inside the goal opening is a
  goal; outside it, it reflects from the end boundary with the boundary tone.
- **Squash (page 10):** both bats are on the right; the right-hand player hits first and the players are enabled in
  turn. A ball reaching the left wall reflects; a ball passing the bats ends the rally.
- **Practice (page 10; the 8550's page 22 gives its scoring):** one bat, the right-hand one. The right score counts
  hits, the left score misses; a miss resets the right score; the game ends at 15 misses or 15 consecutive hits.
- **Scoring and the end (page 8):** after a score the ball serves towards the side that missed. When one side
  reaches 15 "the game is stopped. The ball will still bounce around but no further 'hits' or 'scores' can be made".
  In the model the ball then reflects from all four sides with the boundary tone and no bat touches it.
- **Serve (page 6, pin 8; page 8):** automatic, or manual when the game stops after each score until the serve pin is
  pulsed. The ball serves from the centre line with a direction and angle of the chip's choosing.

### The rifle games (page 11, figures 7 and 8)

Rifle game 1 has a large target (2.5 us by 14 lines) that bounces randomly about the screen. Rifle game 2 has the
target traverse the screen from left to right under control of the serve pin (the data sheet calls it "the ball";
figure 8 draws it the size of the large target). A shot pulse (pin 26) counts a shot and a hit pulse (pin 27, which
the rifle circuit produces from the shot if the sights are on the target) counts a hit, makes the hit tone and
blanks the target "for a short period". After 15 shots the score appears: shots on the left, hits on the right.
Further shots and hits do not count; the game continues.

### The tones

Three tones on pin 3, each a square wave for 32 ms nominal (pin functions, page 6; figure 2, page 7):

| Event | Tone | Exact cycles from the clock | Frequency |
|---|---|---|---|
| Boundary reflection | 488 Hz | 4128 clocks (32 lines a cycle) | 487.44 Hz |
| Bat hit | 976 Hz | 2064 clocks (16 lines) | 974.88 Hz |
| Score | 1.95 kHz | 1032 clocks (8 lines) | 1949.77 Hz |

The data sheet gives the frequencies rounded and the pulse as 32 ms. The divisions chosen are the line rate (15,720
Hz) divided by 32, 16 and 8, and 504 lines (64,512 clocks, 32.06 ms) for the length; that is within 0.1% of 32 ms
and of the three frequencies. The core sends each edge of the pin to `devices::StereoSynth`.

### Choices where the data sheet is silent

- **The arbitrary serve and the random target:** the chip's serve direction, serve angle and target bounces are
  "arbitrary" or "random" with no circuit shown. A 16-bit linear-feedback generator, seeded to `0xACE1` at power-on
  and kept in the state, chooses them. Reset does not reseed it.
- **Serve position:** the ball serves from the centre line (`kCentreLineClock - 1`) at the vertical middle of the
  field, with a shallow angle (or, in four-angle mode, one of the four angles), chosen by the generator.
- **Bat section when the ball straddles two:** the ball's centre line decides the section.
- **Wall reflection position:** the ball is clamped to the boundary and its direction reversed, not mirrored.
- **Soccer goal mouth:** the ball counts as through the opening when its whole five lines lie inside the opening.
- **Squash's scoring:** the data sheet gives only the picture and the alternating turns. A successful hit by a
  player increments that player's score; a miss ends the rally, serves again to the right-hand player and scores
  nothing; the game ends when a player reaches 15. Practice's rule is the 8550's page 22, applied to both chips.
- **Practice's bat:** the single bat is the right-hand player's (the right bat input), as practice's right score
  counting hits implies.
- **Which game with no select pin grounded or several:** the data sheet says only that a pin grounded selects that
  game. The lowest-numbered grounded pin wins; with none grounded the model gives tennis. (Elsewhere the all-open
  case is said to be a seventh, undocumented "handicap" game; the data sheet does not describe it.)
- **A game select change:** resets the game (scores cleared, ball served) as the chip's reset would.
- **The target's speed and motion:** one clock and one line a frame; each wall bounce turns the other axis to a new
  random sign. Rifle game 2's target moves one clock a frame to the right, bouncing off the top and bottom.
- **The target's blanking after a hit:** two frames (about 32 ms, the hit tone's length).
- **Hit and shot pins:** a hit is counted only after a shot, up to 15 shots and never more hits than shots.
- **The exact sync position in the retrace:** the 4 us pulse starts at 58 us, the start of the retrace.
- **Pin 6 in the rifle games:** the target is on the ball pin.
- **The player outputs of the AY-3-8550:** read from page 18: the player's own bat and score, the ball in tennis and
  soccer on the left player's pin, and in squash and practice the ball on the pin of the player whose turn it is.
- **The AY-3-8515's colours for the rifle games:** the page 25 table covers only tennis, soccer, squash and
  practice; the colour model therefore has those four games.

## Models

Each is a value of the `model` sync setting.

| `model` | Console | Chip and lines | Games | Switches and picture |
|---|---|---|---|---|
| `telstar` | Coleco Telstar | AY-3-8500-1, 525 | tennis, hockey (soccer), handball (squash) | game select, a three-level skill switch (bat size, speed and angles in combination), serve mode; black and white |
| `six625` (default) | Generic six-game console | AY-3-8500, 625 | all six, with the rifle games | game select, bat size, ball speed, ball angles, serve mode, serve, gun and fire; black and white |
| `six525` | Generic six-game console | AY-3-8500-1, 525 | all six, with the rifle games | as `six625` |
| `colour525` | Generic colour console | AY-3-8500-1 with the AY-3-8515 colour converter, 525 | tennis, soccer, squash, practice | game select, bat size, ball speed, ball angles, serve mode, serve; the AY-3-8515's colours |
| `twaxis525` | Two-axis console | AY-3-8550-1, 525 | all six, with the rifle games | as `six625` plus the horizontal paddle axes and a horizontal-motion switch; black and white from the composite pin |
| `twaxis625` | Two-axis console | AY-3-8550, 625 | all six, with the rifle games | as `twaxis525` |

- **Coleco Telstar.** The reference says the first Telstar played three games, tennis, hockey and handball, with
  three difficulty levels, on the AY-3-8500-1. The mapping of the three names to the chip's game inputs is taken as
  tennis, soccer and squash; the skill switch's three levels are taken as 1: large bats, slow ball, two angles; 2:
  small bats, slow ball, four angles; 3: small bats, fast ball, four angles. Both are choices: the reference does not
  give the wiring.
- **Colours.** The AY-3-8515's table (page 25), with the ball always white and the field's colour on the score too:

  | Game | Background | Field and score | Right player | Left player |
  |---|---|---|---|---|
  | Tennis | Green | Yellow | Magenta | Blue |
  | Soccer | Blue | Cyan | Dark Blue | Red |
  | Squash | Magenta | Light Red | Blue | Yellow |
  | Practice | Cyan Green | Green | Brown | Blue |

  The RGB values are approximations of the table's NTSC colour names.

### Atari Home Pong and Super Pong: left out

Atari's Home Pong (C-100) and Super Pong (C-140) are **not** modelled. `atpong2.txt` gives only their model numbers,
years, that the C-100 played one game and the C-140 four, and that Atari made its own chip with digital on-screen
scoring and sound. It gives no timing, no picture sizes or positions, no game rules, no scoring or sound behaviour,
and the reference set has no screenshots of either. There is not enough for an honest model.

### Left out, and open items

- The launcher's model cards (`ui/models/pong/*.png`): they need a photograph from the network, which is not
  available here.
- The documentation site's screenshots for this core (`tools/site/shots.py --core pong`): left for the same reason;
  `site/catalogue.json` and `docs/machines.md` are up to date.
- The seventh "handicap" game (no game pin grounded): not in the data sheet.
- The data book's external circuits: random speed/angles (figure 13), black and white bats on a grey background
  (figure 16), the four-player configuration (figures 17 and 18), the rifle interface (figure 9) and the VHF
  modulator (figure 10).
- The AY-3-8515 itself as a part: only its colour table is modelled, in the core.
- Colours for the rifle games (not in the page 25 table).
- The AY-3-8610 "Superstar" and its relatives.
- The two-axis models' vertical range for horizontal motion is their own half of the net, as page 20's restriction
  says; the exact mechanical limits of the pots are not given.

## Controls

Paddles are analogue axes; keys and gamepads move them with buttons. The switches are buttons, so they can be
changed while playing.

| Control | Kind | What it does |
|---|---|---|
| `P1 Paddle`, `P2 Paddle` | axis 0 to 1000, neutral 500 | the left and right players' bat lines: 0 the bottom of the travel, 1000 the top, 500 the middle |
| `P1 Paddle Up` / `Down`, `P2 Paddle Up` / `Down` | button | moves the paddle 25 of 1000 each frame |
| `P1 Paddle X`, `P2 Paddle X` | axis 0 to 1000 (two-axis models) | the bat's horizontal position in its own half of the net; driven by the pointer over the picture |
| `Game Select` | button | steps through the model's games |
| `Skill Level` | button (Telstar) | steps through the three skill levels |
| `Bat Size`, `Ball Speed`, `Ball Angles` | buttons (other models) | large/small bats, slow/fast ball, two/four angles |
| `Serve Mode` | button | automatic or manual serve |
| `Serve` | button | serves when the ball is waiting |
| `Horizontal Motion` | button (two-axis models) | the AY-3-8550's pin 1: horizontal bat motion on or off |
| `Fire`, `P1 Gun X`, `P1 Gun Y` | button and axes (models with rifle) | the shot; the sights, driven by the pointer over the picture, give the hit pulse when they are on the target |
| `Reset`, `Power` | buttons | the chip's reset pin; a cold power-on |

In practice the chip uses only its right bat input, so the first paddle plays the single bat. The bat starts at the
middle of the field and answers the paddle from the first frame.

`default_bindings()`: `P1 Paddle Up`/`Down` on W and S, Pad1 up/down and left stick; `P2 Paddle Up`/`Down` on the
arrow keys and Pad2; `Game Select` on Tab, Pad1 X and Back (and the mouse middle button); `Serve` on Space, Pad1 A
and Start (and Mouse Left); `Serve Mode` on M and Pad1 B; `Bat Size` on B and Pad1 Y; `Ball Speed` on V and Pad1 RB;
`Ball Angles` on C and Pad1 LB; `Skill Level` on K and Pad1 Y; `Horizontal Motion` on H and Pad1 Right; `Fire` on F,
Pad1 A and Mouse Left; `Reset` on R, Pad1 Guide and Mouse Right.

## Settings

- Sync: `model` (above).
- Cosmetic: `volume`, 0 to 100 (default 50), the loudness of the three tones.

## Tests and results

- `src/devices/games/ay38500/tests/ay38500_tests.cpp` (`[ay38500]`): 25 test cases, 2316 assertions, all passed.
  Frame and line lengths on both versions, sync and blanking, each game's field, boundaries, bats, score digits and
  the 8550's fixed baselines, bat sizes, seven-segment digits, the ball's step for each speed and angle, each
  quarter of a bat in both angle modes, wall reflections, scoring to 15 and the stop, soccer's goal openings,
  practice and squash scoring, manual serve, the three tones' frequencies and length, both rifle games, the game
  select pins, the 8550's horizontal motion and composite pin, and state round-trips.
- `src/cores/pong/tests/pong_tests.cpp` (`[pong]`): 13 test cases, 716,462 assertions, all passed. Every model's
  raster, controls and parts; the default bindings; the 625 and 525 pictures; the paddles and their buttons; the
  switches; Telstar's games and skill levels; the rifle; the colour console's colours; the two-axis console's
  sideways movement; a score and Reset; 600 frames of sound giving 10 seconds at 60 Hz and about 12 at 50 Hz; and a
  saved state replaying the same.
- `[allcores]` and `[testrom][allcores]` pass. The full `[testrom]` tag also runs the golden test over every core's
  test ROM; this core has none (its games are in the chip and it needs no firmware), so it has no part in that test.
  The full tag was started and did not finish within the time available on this shared machine (more than 30
  minutes of CPU); nothing in the pong change affects it.
- Pictures were dumped with `vitrine-cli run --core pong --sync model=... --frames ... --dump ...` for tennis,
  soccer, squash, practice, the rifle game, the colour console and the two-axis console, and compared with the
  reference screenshots (`8500tennis.gif`, `8500football.gif`, `8500squash.gif`, `8500solo.gif`).

## Decisions

1. The chip's positions and sizes come from figure 1 (page 7) for the 8500 and figure 3 (page 19) for the 8550, and
   its line counts from the notes to figure 1; the 8550's fixed squash bat is at 41.5 us as its figure 3 shows.
2. The ball's bat-section-to-angle mapping is the natural top-to-bottom one: steep up, shallow up, shallow down,
   steep down; the two-angle mode sums the top pair and the bottom pair.
3. A forward in soccer sends the ball towards the goal it attacks whether it came from behind or out of the goal
   (figures 4a and 4b); it never reverses a ball coming from the centre side and never passes one from the goal
   side.
4. The random choices (serve, target) are a seeded LFSR in the chip's state, not any host randomness.
5. The tones are the line rate divided by 32, 16 and 8, each for 504 lines.
6. The picture is the whole raster less blanking, two pixels a clock, with the aspect of a 4:3 television (virtual
   width 377 at 625 lines, 316 at 525).
7. The console switches are buttons (not sync settings) so they can be changed while playing; the paddles are
   axes with key and pad buttons beside them; the two-axis models' sideways axes are driven by the pointer.
8. Atari's home Pong systems are left out for want of any description of their behaviour in the references.
9. The Telstar's game names and skill levels are mapped to the chip's inputs as listed above, since the reference
   gives the names and the number of levels only.

## References

- General Instrument, *Television Game Circuits* data book, 1978 (local scan): AY-3-8500 / AY-3-8500-1 pages 4 to
  15, AY-3-8550 / AY-3-8550-1 pages 16 to 24, AY-3-8515 page 25, figures 1 to 4b, 7 to 13, 14 to 18.
- Pong-Story pages kept locally: `gi8500`, `coleco`, `coleco_telstar`, `coleco_arcade`, `ody2001`,
  `pongstory-gi`, `pongstory-atpong1`, `atpong2`; and the screenshots `8500tennis.gif`, `8500football.gif`,
  `8500squash.gif`, `8500solo.gif` (used only to read the picture's shapes and dashes, not copied).
- Wikipedia's AY-3-8500 article (local copy), for context only: the names of the family and the "handicap" game
  it mentions. Nothing was taken from it into the model.

No code was taken from any emulator or HDL core. The device and core are Vitrine's own work from the documents
above.
