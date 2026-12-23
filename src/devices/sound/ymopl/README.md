<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Yamaha OPL2 and OPL3

`YmOpl` wraps Aaron Giles' BSD-licensed ymfm (`external/ymfm`, the copy in MAME) as a YM3812, the AdLib card's chip, or a
YMF262, the later Sound Blasters'. Both have the two timers, by which programs find the card.

The machine supplies times in its own sound clock, relative to the frame's start, and brings the chip up to the present
before each access. The chip's clock is a whole multiple of it. Samples are made at the chip's own rate (49716 Hz) and go into
the machine's `StereoSynth` as steps. The analogue filters after the converter are left out.
