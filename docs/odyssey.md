<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Odyssey

Status: a behavioural reconstruction of the discrete Magnavox console. Component values and
loaded test voltages constrain the model. The scans do not give factory trim angles, transistor
curves, a loaded scope trace or measured crossing times. Screen calibration and switching
thresholds below are estimates, not measurements.

## From sync to light

References are Magnavox service manual 6500 (scan pages 1, 3-5, 6-8 BLAK, 9-11 BK12,
12 adjustments and 13-14 rifle), David Winter's stitched 1TL200BLAK diagram and Pong-Story
(odymodul, odycarts and cart1-12, Odyssey FAQ and system pages). These are reading material,
with no redistribution licence assumed. Code and new overlays are GPL-3.0-or-later.

* TP1 is 5.6 V (6.2 on BK12). J10 R2 C1 gives 150k x 470 pF = 70.5 us before R38
  (50k range), J9 gives 180k x 0.1 uF = 18 ms before R39 (100k). These are relaxation
  time constants, not periods. Assume trimmers adjusted to US TV lock, 15750 Hz and 60 Hz.
  Use 262 whole lines per field (15720 Hz, 63.61 us), 640 clocks each, 10,060,800 Hz,
  47 clocks of H sync and three lines of V sync. The TV sees 530 x 243 active samples
  from (90,16) before overscan. J12 shows 2 V spot pulses into diode ORs with sync
  clamping, so white saturates even at coincidence. No RF carrier, audio, score or rail rebound.
* Each 703493-2 uses C1 1500 pF and R2 100k (150 us), C3 0.15 uF and R6 270k
  (40.5 ms). Q1/Q3 recover after the sync step. With Vbe = 0.7, the reference
  headroom H = 5.6 - 0.7 = 4.9 V. For deficit d the recovery takes RC ln(1+d/H).
  Use the difference from the early limit, normalised to full travel, since neither the
  clamp offset nor overscan is specified. For HORIZONTAL, 15+25+6.8 = 46.8k gives
  unloaded 3.805 to 0.814 V. Use the **loaded** J5/J6 labels 3.6 to 1.8 instead.
  VERTICAL 18+50+15 = 83k gives 4.386 to 1.012 V unloaded, labelled 4 to 2.
  The respective delay spans are 150 ln(1+1.8/4.9) = 46.93 us and
  40.5 ln(1+2/4.9) = 13.86 ms. Calibrate those spans to the active picture
  (52.68 us and 15.46 ms, per checkout item 13). Evaluate ln via
  2(z+z^3/3+z^5/5), z=d/(2H+d). Both players thus reach centres 90..620 and
  16..259, including the hidden edges. J8 uses the same conversion beyond the screen.
* Q2 pulse C2 = 120 pF, R = 27k plus 0..50k (R6,17,26,32). Q4 C4 = 0.1 uF,
  R = 10k plus 0..15k (R4,28,31). Approximate the second switch by half recovery,
  t = RC ln 2. Width 2.25..6.40 us (22.6..64.4 samples), height 0.693..1.733 ms
  (10.9..27.2 lines). Start at 5k and 2k extra (26.8 samples by 13 lines).
  These are common service settings for like modules. A wall has R21 120k instead,
  8.316 ms or 131 lines with pin 10 driven, otherwise Q4 stays cut off (full height).
  Start the shortened gate halfway down the screen as a volleyball net. R11+R12 = 15..40k against R15 47k,
  so V = 5.6R/(47+R) = 1.355..2.575 V before loading. With pin 12, R10 39k
  parallels 47k giving 2.31..3.65 V. Refer each change to the marked 2.8 V at
  mid-travel in normal play to account for bias. R20 820k is small in conductance
  against the width network and is neglected.
* Ball C1 (master board) = 220 uF. Either flip-flop drives through R6 || R7
  (1k || 1k = 500 ohms). J15 pin 6 is marked 0.4..5.4 V, J16 0.4..5.4.
  R = 500 + 2700 + SPEED (9000..0 ohms), shunt R13 = 33000.
  Target = drive x 33000/(33000+R), tau = 220 uF x (R || 33000).
  Fast gives 0.365..4.923 V and 0.642 s, slow 0.292..3.942 V and 1.960 s.
  From 3.6 to 1.8 V use tau ln((3.6-low)/(1.8-low)), about 0.52 and 1.54 s.
  Return uses tau ln((high-1.8)/(high-3.6)), about 0.55 and 3.60 s.
  Limit the excursion at the sheet's 1.5..4.5 V. BK12 R2 is 1k instead of 2.7k.
* English has 10k + 100k + 10k between steering diodes. Use the marked 1..4.8 V
  at the wiper, Thevenin resistance (10+100u)(110-100u)/120 k at fraction u.
  Add R9 8.2k (parallel R14 6.8k when 42 meets 44), times C4 47 uF.
  Normal tau is 0.816..1.795 s, strapped 0.605..1.585 s. Thus moving the wiper
  changes curvature even in flight. Integrate by backward Euler per scanline in microvolts.
  These are first-order equivalents. Sync charge injection, diode drops under changing
  load, R8 and leakage are absorbed in calibration. Reset steers the latch back from
  a missed ball. It does not teleport a flying spot to centre.

## J2

The lines on the left of J2 illustrate a card. They do not live on the motherboard.
The following is the working trace, including service and unused contacts.

|Odd|Connection|Even|Connection|
|---|---|---|---|
|1|NC|2|battery|
|3|47 uF C2|4|regulator input|
|5|P2 vertical|6|regulated supply|
|7|NC on BLAK|8|P1 supply|
|9|P1 reset pole|10|wall R21 height return|
|11|J16 steering|12|wall R10|
|13|matrix wall coincidence|14|wall supply|
|15|P2 reset pole|16|wall R20 bias|
|17|J16 other steering|18|R47 matrix pull-up|
|19|P1 generator 8|20|ball supply|
|21|P2 generator 8|22|matrix supply|
|23|SCR anode|24|rifle supply|
|25|ball generator 8|26|100 uF C12|
|27|SCR via R16|28|P2 horizontal|
|29|vertical sync|30|English FF output|
|31|matrix 3|32|fast C1 via 1.2k|
|33|SCR via D4|34|speed input|
|35|matrix 7|36|ball FF output|
|37|summer P1 tap|38|common reset pole|
|39|summer P2 tap|40|ball R8|
|41|W3|42|English wipers|
|43|NC|44|ball R14|

D6/D7 take the common ball pulse and D1/D2 the player taps. With 18 high the
two taps instead form a player coincidence. SCR1 stays conducting after a pulse,
dropping its anode from 4.8 to 0.82 V until reset Q2 shunts it. R16 and R46
are both 10k so a 2 V pulse gives 1 V, above the marked 0.6 V gate threshold.
A wired generator then loses its output pull-up. The manual calls the rifle sensor
an LDR. As on p.13 any bright spot can fire the circuit, regardless of which one
the SCR extinguishes.

## Cards and the game box

The sync setting `card` selects 1 to 12 at power on. Zero uses `links`, for example
`2-4;6-8;8-20`. Each group is a continuous conductor. Shared pins merge groups.
The card has no bytes to load, so there is no file format or media slot. The buttons
Card 1 through Card 12 and Custom Card also work during play. Pulling a card breaks
power and the replacement starts with fresh charges. The knobs keep their positions.

The following lists omit 2-4, common to every row. Verified the BLAK table against
the ten rows on the stitched sheet and the Pong-Story board drawings (odd pins at
left, evens in reverse at right). BLAK omits 21-23 on 4. The physical layout and
BK12 sheet 6500-11 include it, so that P2 can disappear. The latter sheet also
supplies 11 and 12. Pong-Story warns only 1-10 were continuity tested. 11 was
planned for Basketball and withdrawn. The retail game used 8.

|Card|Other links|Visible output and contacts|
|---|---|---|
|1|6-8-14-16-20-22;30-34;31-39;35-37|Both players return the ball. Full line, no wall return.|
|2|6-8|Two players, no contact circuit.|
|3|6-8-10-20-22;30-34;31-39;35-37;42-44|Two players and returning ball, faster English.|
|4|6-8-18;21-23;33-37-39|Two players. Touch blanks P2.|
|5|6-8-10-20-22;21-23-25;30-34;31-33-39;35-37|Ball touching P2 blanks both of them. P1 returns it.|
|6|3-5-9;26-28-38|P2 alone, drifting after knob movement or reset.|
|7|6-8-10-14-16-20-22;13-27;23-25;30-34;31-39;35-37;42-44|Both return the ball. Net blanks it.|
|8|6-8-12-14-20-22;9-11-13;15-17;31-39;34-36;35-37|Both play towards the left wall. J16 sends the ball back.|
|9|6-24;21-23|P2 alone. Rifle blanks P2.|
|10|6-8-10-20-22-24;23-25;30-34;31-39;35-37|Both players return the ball. Rifle blanks the ball.|
|11|As 8 plus 38-40|Same picture. Extra reset path unresolved (40 NC on BK12).|
|12|3-5-7;6-8-18;21-23;26-28;33-37-39|Two players, P2 drifts and can be caught.|

On 6 and 12 the capacitors see the two halves of each divider in parallel.
At mid travel C12 gives 100 uF x (19.3k || 27.5k) = 1.134 s and C2 gives
47 uF x (40k || 43k) = 0.974 s. On 6, reset can discharge C12 and the first
button discharges C2. The ball and player generators' short pulses reset each
scan, so states hold the four slower capacitor voltages, J15 and J16, SCR1,
the live card, knobs and input history, TV timing, silent sample phase and counters.

### Playing

The left player uses A/D and W/S, with Q/E for English and Space for reset.
The right player uses the arrows, K/L and Return. Use Z/X for speed and N/M
for the wall. A pad's left stick turns the position knobs, right stick up/down
turns English and A resets. Right stick left/right controls speed on pad 1
and the wall on pad 2. These are incremental controls. Movies and Lua also
have eight absolute axes, each 0..1000. The dials stay put when keys are released.
Use the digit keys (0 for 10), Minus (11), Equals (12) or C (your own links) to change card.

Drag with the left or right mouse button to steer the corresponding player.
Middle drag sets the two English knobs with X and Y. Mouse X1 sets speed
and centre. For the rifle, aim with the pointer and click left or use Pad1 B.
One trigger edge samples one field through the TV's light sensor, before
the overlay. A lamp outside the screen cannot be seen. Release to rearm.
Reset restores a blanked target. If the ball is lost on the right use P2
reset to send it left, and vice versa. Bring English near mid travel if
it has gone above or below the screen.

`width` and `height` are sync settings in kilohms. `overlay` is cosmetic.
Select Off for a bare dump. The sheets are original guides based on game
descriptions in the local Wikipedia Odyssey article, FAQ section 4 and
Pong-Story's game list. They don't supply paper cards, dice, timers or scores.

|Guide|Card|Play|
|---|---|---|
|Table Tennis|1|Keep the ball in play. The optional green table is ours. The original uses bare glass.|
|Hockey|3|Only shots into the gold goals count.|
|Football|3, 4|Kick, pass or punt on 3. Switch to 4 for a run and try to catch the runner. Track yards on paper.|
|Ski|2|Take turns through numbered gates. Time the runs and agree penalties for misses.|
|Simon Says|2|A caller names a body part. Race to it on your figure when the caller says Simon says.|
|Cat and Mouse|4|Guide P2 through the maze to the ring before P1 catches it.|
|Haunted House|4|Collect clues in numbered rooms as P2 and evade the ghost.|
|Submarine|5|Steer the target past the firing line. P1 aims a torpedo with English.|
|Roulette|6|Place bets and spin P2's dials without looking. Read the sector where the spot settles.|
|Analogic|3|Take opposite parities. Move to a square whose digit makes the required sum with the opponent's move.|
|States|6|Ask a state question and steer to the answer. The tile numbers are alphabetical, Alabama to Wyoming.|
|Tennis|3|Serve into the opposite service box and use tennis scoring.|

## Models, decisions and open items

* `odyssey` follows 1TL200BLAK. `bk12` follows the revised sheets. At 6.2 V use
  5.5 V headroom. The vertical delay pair becomes 300k x 0.15 uF = 45 ms.
  Treat the revised control dividers as trimmed to the same usable travel.
  Width bases for P1, P2, ball and wall are 15, 22, 12 and 15k, giving
  12.5, 18.4, 10.0 and 12.5 samples before the trim. Ball height starts
  at 4.7k x 0.1 uF x ln 2 = 0.326 ms. R15 is 39k and R9 10k.
  Q3 and C21 at the accessory jack and the finer loading changes are unresolved.
* `odyssee` represents the first German ITT Schaub-Lorenz issue. The FAQ
  calls it a repackaged US unit. No retiming values are supplied, so it
  retains US timing. No separate European export circuit is assumed.
* `overkal` is a functional Spanish switch model. overkal.htm says five
  buttons and seven games but its photo shows six numbered buttons and its
  list names eight games. The main Odyssey page also counts eight. Use
  functions 1-6 by game equivalence, no rifle or custom board. The common
  controller definition still lists the other buttons, which have no effect.
  Assume local 625/50 lock, 312 whole lines at 50 Hz (15600 Hz), 288 active.
  The tennis photograph shows players about 28 pixels across in roughly 315,
  a line about half that wide. Use 50k total at default width (42 samples)
  and 26 lines for the players. Switch order, capacitor values and exact
  TV adjustment remain estimates.
* The working model reduces the gate matrix to coincidences on the available
  paths. It does not solve arbitrary shorts, floating inputs, reversed tap
  assignments or unused pins on experimental boards. The displaced wall uses
  two thirds of the calculated open-circuit change as a loading estimate
  (about 3.53 V at midpoint). The line after a hit is the first blank line.
  No measured diode thresholds, spot tolerances, free-running sync drift,
  gun optics or cold-start transients. Width and height trims are grouped.
* panoramic_telematch.htm and the board photos show two extra adjustable
  goal lines with gaps. The extra boards' gates and five switch combinations
  are missing. Leaving out Telematch avoids giving it Odyssey Football.
* The supplied set has no timing or serve diagrams for Ping-O-Tronic,
  Videomaster Home TV Game or VideoSport MK2. teletenis.htm describes a
  different Spanish Interton relative. Epoch TV Tennis Electrotennis lacks
  return and serve logic. Philips ES 2201 lacks the card circuits.
* odyssey_other.htm describes automatic serve, rail rebound, mechanical
  scoring and beeps on the TI-based 100, but gives no Hockey goal geometry,
  serve trajectory or English response. The 200 adds Smash, four-player play
  and moving score marks without specifying their limits or the bat pairings.
  The 400 adds numeric scores between points and a winner indication. The
  500 uses coloured figures whose shapes and collision extents are missing.
  None supplies enough detail for a separate circuit here. The 300 uses
  GI's AY-3-8500 and belongs with the Pong chips.
* Launcher photographs in ui/models/odyssey are deferred to the main session.
  No processor, instruction services, memory bus, firmware or test ROM exists.
  The inventory already excludes cores with empty firmware lists.

## Verification

The nine [odyssey] cases pass on MSVC Debug (980 assertions). They cover
positions, sizes, contacts and movement for every wiring, both crossing
directions, English, a sustained rally, reset, light and dark rifle shots,
all cosmetic sheets, live changes, state replay and pinned video hashes per
model. The CLI dump gave 600 frames and 480000 silent stereo samples per
channel. Inspected all twelve card pictures with Lua-controlled knobs and
the 600th frame. [allcores], [starts], [catalogue] and the test ROM inventory
passed, as did the complete [testrom] run on retry. [media] exits 1 in the
standalone short-tape parser test, reproduced independently of this core.
See [the run log](odyssey-progress.md) for the commands.
