<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Toshiba T6W28

The Neo Geo Pocket's sound: an SN76489 whose four voices have a loudness for each ear. It has two places to write to.
The left one takes the three tones' periods and the left loudnesses. The right one takes the noise's rate, a period for
the noise of its own where the SN76489 would have the third tone's, and the right loudnesses.

It is a rewrite of ares @ 620acad1fa `ares/component/audio/t6w28` (ISC, Near).

- Half a wave lasts as many ticks as the period says, as on the SN76489 and in MAME. ares has one more.
- A step of loudness is two decibels.

## Open

The feedback of the white noise is not agreed on. We have a register of fifteen bits fed from its two lowest, which runs
through 32767 states; MAME's source has that and then sets the values of the SN76489A instead, and ares feeds from bits
0 and 2, which gives a shorter round. A recording of a console would settle it.
