<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NEC cassette images

T88 carries timed records in 4800 Hz ticks. CMT and CAS here are unframed serial
bytes. The reader emits alternating levels for the deck at its standard 3.5 MHz
reference rate. Framing follows MAME pc88_t88.cpp. Raw images have synthetic
leaders. The extension alone cannot reveal a raw recording's original baud rate.

A raw image may hold several files of the monitor one after another (Cross Chase is a loader and its program); the
machine stops the tape after each, so each gets a leader of its own. Mitsubishi's MULTI 8 records the same bytes with
the same tones, at 600 baud, and its core (`src/cores/multi8/`) reads its tapes here too.
