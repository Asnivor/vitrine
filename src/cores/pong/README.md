<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Pong consoles

The `pong` core, in `pong.cpp`: General Instrument's AY-3-8500 and AY-3-8550 one-chip TV games
(`devices/games/ay38500`), the whole raster less blanking mixed from their video pins, the chip's three tones through
`StereoSynth`, the console switches as buttons and the paddles as analogue axes with key and pad buttons beside them.
Models: Coleco's Telstar, six-game consoles at 625 and 525 lines with the rifle games, a colour console with the
AY-3-8515's palette, and two-axis consoles with the AY-3-8550. See `docs/pong.md`.
