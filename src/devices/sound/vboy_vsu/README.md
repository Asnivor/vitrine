<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Virtual Boy's sound (VSU)

`VboyVsu` is the sound of the Virtual Boy: five voices with waves of 32 steps of six bits, one of noise, an envelope for
each, a length after which a voice stops by itself, and a pitch that slides or shakes for the fifth.

Written from the "Virtual Boy: Sacred Tech Scroll" by Guy Perfect (perfectkiosk.net, edition of 21 May 2026), which
says what the chip does with each number on its way out: a volume of four bits times an envelope of four, the upper five
of that and one more, times the wave's six; the voices' sum without its lowest four bits; 41,667 times a second.

- `sample()` gives the next of those samples, 0 to 685 for each side, with nothing smoothed: what the chip folds over
  by itself is in it, and the machine puts it into a band-limited synth as steps.
- The waves can only be written while every voice is silent, and the modulation only while the fifth is.
- A sweep that would leave the range stops the fifth voice even if sweeping is off, as on the machine.

## Open

- A voice that is switched on with a running envelope stays silent for its first 5 to 10 ms on the machine; it is not
  known why, and ours plays.
- A new sweep interval takes effect at once. On the machine it waits for the end of the stretch if it has passed already.
